#include "pch.h"
#include "win98dialog.h"

#include <uxtheme.h>
#include <WtsApi32.h>

#include <string>
#include <vector>

#include "logonframe.h"
#include "usertileelement.h"

#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "wtsapi32.lib")

using namespace Microsoft::WRL;

namespace
{
	enum class Kind { None, Logon, ChangePassword, NoPassword, Users, Status, Message, CloseProgram, Options };

	// Control numbers as they are in Windows 98's mprserv.dll
	struct Layout
	{
		int dialog;
		int userName;
		int password;
		int domain;      // 0 when the dialog has no domain box
		int unused[4];   // controls with nothing behind them here, hidden
	};

	const Layout c_layouts[] =
	{
		{  2, 30, 31,  0, {} },                   // Welcome to Windows
		{ 13, 30, 31,  0, {} },                   // Enter Windows Password
		{  1, 21, 23, 25, { 26, 28, 29, 30 } },   // Enter Network Password
	};

	const int c_idIcon = 32;
	const int c_dlgChangePassword = 4;
	const int c_changeIds[] = { 51, 52, 53 };     // old, new, confirm
	const int c_dlgCloseProgram = 2;
	const int c_idTaskList = 3;
	const int c_idShutDown = 4;

	// Controls of the dialogs built here
	const int c_idList = 1000;
	const int c_idRadioShutDown = 1001;
	const int c_idRadioRestart = 1002;
	const INT_PTR c_resultOptions = 100;

	struct Screen
	{
		Kind kind = Kind::None;

		ComPtr<LCPD::ICredential> credential;
		ComPtr<LCPD::ICredentialEditField> userNameField; // only "Other user" has one
		std::vector<ComPtr<LCPD::ICredentialEditField>> passwordFields;
		std::wstring userName;

		std::wstring caption;
		std::wstring text;
		UINT flags = 0;

		// Filled in by the dialog
		std::vector<std::wstring> typed;
		std::wstring typedName;
		CDUIUserTileElement* chosen = nullptr;
		std::vector<CDUIUserTileElement*> tiles;
		UINT option = 0;
	};

	Screen g_pending;
	UINT_PTR g_timer = 0;
	HWND g_dialog = nullptr;
	const Layout* g_layout = nullptr;

	HMODULE LoadResources(const wchar_t* name)
	{
		return LoadLibraryExW(name, nullptr,
			LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_SEARCH_SYSTEM32);
	}

	HMODULE Mpr()
	{
		static HMODULE module = LoadResources(L"mprserv98.dll");
		return module;
	}

	HMODULE Kernel()
	{
		static HMODULE module = LoadResources(L"kernel98.dll");
		return module;
	}

	// HKLM\SOFTWARE\AuthUX, DWORD Win98Dialog, 2 unless set to 13 or 1
	const Layout* ChooseLayout()
	{
		DWORD id = 2;
		DWORD size = sizeof(id);
		RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\AuthUX", L"Win98Dialog", RRF_RT_REG_DWORD, nullptr, &id, &size);

		for (const Layout& layout : c_layouts)
		{
			if (layout.dialog == static_cast<int>(id))
				return &layout;
		}
		return &c_layouts[0];
	}

	// A dialog template made in memory, for the screens 98 has no layout for here
	class Template
	{
	public:
		enum : WORD { Button = 0x80, Static = 0x82, ListBox = 0x83 };

		Template(const wchar_t* title, short cx, short cy)
		{
			Dword(WS_POPUP | WS_CAPTION | DS_MODALFRAME | DS_SETFONT);
			Dword(0);
			m_data.push_back(0); // item count
			m_data.push_back(0);
			m_data.push_back(0);
			m_data.push_back(cx);
			m_data.push_back(cy);
			m_data.push_back(0); // no menu
			m_data.push_back(0); // standard class
			String(title);
			m_data.push_back(8);
			String(L"MS Sans Serif");
		}

		void Add(WORD type, DWORD style, short x, short y, short cx, short cy, WORD id, const wchar_t* text)
		{
			if (m_data.size() & 1)
				m_data.push_back(0);
			Dword(style | WS_CHILD | WS_VISIBLE);
			Dword(0);
			m_data.push_back(x);
			m_data.push_back(y);
			m_data.push_back(cx);
			m_data.push_back(cy);
			m_data.push_back(id);
			m_data.push_back(0xFFFF);
			m_data.push_back(type);
			String(text);
			m_data.push_back(0); // no creation data
			++m_data[4];
		}

		LPCDLGTEMPLATEW Get() const { return reinterpret_cast<LPCDLGTEMPLATEW>(m_data.data()); }

	private:
		void Dword(DWORD value)
		{
			m_data.push_back(LOWORD(value));
			m_data.push_back(HIWORD(value));
		}

		void String(const wchar_t* text)
		{
			do { m_data.push_back(*text); } while (*text++);
		}

		std::vector<WORD> m_data;
	};

	BOOL CALLBACK UseClassicControls(HWND child, LPARAM)
	{
		SetWindowTheme(child, L" ", L" ");
		return TRUE;
	}

	void PrepareWindow(HWND dialog)
	{
		SetWindowTheme(dialog, L" ", L" ");
		EnumChildWindows(dialog, UseClassicControls, 0);

		RECT rc;
		GetWindowRect(dialog, &rc);
		SetWindowPos(dialog, nullptr,
			(GetSystemMetrics(SM_CXSCREEN) - (rc.right - rc.left)) / 2,
			(GetSystemMetrics(SM_CYSCREEN) - (rc.bottom - rc.top)) / 2,
			0, 0, SWP_NOSIZE | SWP_NOZORDER);
		SetForegroundWindow(dialog);
	}

	std::wstring Text(HWND dialog, int id)
	{
		WCHAR buffer[256] = {};
		GetDlgItemTextW(dialog, id, buffer, ARRAYSIZE(buffer));
		std::wstring result = buffer;
		SecureZeroMemory(buffer, sizeof(buffer));
		return result;
	}

	void Put(const ComPtr<LCPD::ICredentialEditField>& field, const std::wstring& text)
	{
		Microsoft::WRL::Wrappers::HString value;
		LOG_IF_FAILED(value.Set(text.c_str()));
		LOG_IF_FAILED(field->put_Content(value.Get()));
	}

	std::vector<CDUIUserTileElement*> CurrentTiles()
	{
		std::vector<CDUIUserTileElement*> tiles;
		CLogonFrame* frame = CLogonFrame::GetSingleton();
		if (!frame || !frame->m_LogonUserList || !frame->m_LogonUserList->m_UserListSelector)
			return tiles;

		DirectUI::Value* value = nullptr;
		auto children = frame->m_LogonUserList->m_UserListSelector->GetChildren(&value);
		if (children)
		{
			for (UINT i = 0; i < children->GetSize(); ++i)
				tiles.push_back(static_cast<CDUIUserTileElement*>(children->GetItem(i)));
		}
		value->Release();
		return tiles;
	}

	std::wstring TileName(CDUIUserTileElement* tile)
	{
		Microsoft::WRL::Wrappers::HString name;
		if (tile->m_dataSourceUser)
			LOG_IF_FAILED(tile->m_dataSourceUser->get_DisplayName(name.ReleaseAndGetAddressOf()));
		else if (tile->m_dataSourceCredential)
			LOG_IF_FAILED(tile->m_dataSourceCredential->get_LogoLabel(name.ReleaseAndGetAddressOf()));

		const wchar_t* raw = name.GetRawBuffer(nullptr);
		return (raw && *raw) ? raw : L"Other user";
	}

	// The programs on the signed in user's desktop, which this screen covers
	BOOL CALLBACK AddTask(HWND window, LPARAM param)
	{
		HWND list = reinterpret_cast<HWND>(param);
		WCHAR title[256] = {};
		if (IsWindowVisible(window) && !GetWindow(window, GW_OWNER)
			&& !(GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW)
			&& InternalGetWindowText(window, title, ARRAYSIZE(title))
			&& wcscmp(title, L"Program Manager") != 0)
		{
			DWORD process = 0;
			GetWindowThreadProcessId(window, &process);
			LRESULT index = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(title));
			if (index >= 0)
				SendMessageW(list, LB_SETITEMDATA, index, process);
		}
		return TRUE;
	}

	void ListTasks(HWND list)
	{
		HDESK desktop = OpenDesktopW(L"Default", 0, FALSE, DESKTOP_READOBJECTS | DESKTOP_ENUMERATE);
		if (!desktop)
			return;
		EnumDesktopWindows(desktop, AddTask, reinterpret_cast<LPARAM>(list));
		CloseDesktop(desktop);
		SendMessageW(list, LB_SETCURSEL, 0, 0);
	}

	// Ends a process with the signed in user's rights only, never this screen's
	bool EndTaskAsUser(DWORD process)
	{
		DWORD ourSession = 0;
		DWORD session = 0;
		if (!ProcessIdToSessionId(GetCurrentProcessId(), &ourSession)
			|| !ProcessIdToSessionId(process, &session) || session != ourSession)
			return false;

		HANDLE token = nullptr;
		if (!WTSQueryUserToken(ourSession, &token))
			return false;

		bool ended = false;
		if (ImpersonateLoggedOnUser(token))
		{
			HANDLE handle = OpenProcess(PROCESS_TERMINATE, FALSE, process);
			if (handle)
			{
				ended = TerminateProcess(handle, 1) != FALSE;
				CloseHandle(handle);
			}
			if (!RevertToSelf()) // never carry on as someone else
				FAIL_FAST();
		}
		CloseHandle(token);
		return ended;
	}

	void InitDialog(HWND dialog, Screen* screen)
	{
		switch (screen->kind)
		{
		case Kind::Logon:
		{
			// 98 gives the network dialog its own icon, the other two share one
			HICON icon = static_cast<HICON>(LoadImageW(Mpr(),
				MAKEINTRESOURCEW(g_layout->dialog == 1 ? 121 : 120), IMAGE_ICON, 32, 32, LR_SHARED));
			if (icon)
				SendDlgItemMessageW(dialog, c_idIcon, STM_SETICON, reinterpret_cast<WPARAM>(icon), 0);

			for (int id : g_layout->unused)
			{
				if (id)
					ShowWindow(GetDlgItem(dialog, id), SW_HIDE);
			}

			SetDlgItemTextW(dialog, g_layout->userName, screen->userNameField ? L"" : screen->userName.c_str());
			SendDlgItemMessageW(dialog, g_layout->userName, EM_SETREADONLY, !screen->userNameField, 0);
			if (g_layout->domain)
				EnableWindow(GetDlgItem(dialog, g_layout->domain), !!screen->userNameField);
			SendDlgItemMessageW(dialog, g_layout->password, EM_LIMITTEXT, 127, 0);
			SetFocus(GetDlgItem(dialog, screen->userNameField ? g_layout->userName : g_layout->password));
			break;
		}
		case Kind::ChangePassword:
			// Details would list network passwords, there are none to list
			ShowWindow(GetDlgItem(dialog, 101), SW_HIDE);
			ShowWindow(GetDlgItem(dialog, 102), SW_HIDE);
			ShowWindow(GetDlgItem(dialog, 203), SW_HIDE);
			SetFocus(GetDlgItem(dialog, c_changeIds[0]));
			break;
		case Kind::Users:
			for (CDUIUserTileElement* tile : screen->tiles)
				SendDlgItemMessageW(dialog, c_idList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(TileName(tile).c_str()));
			SendDlgItemMessageW(dialog, c_idList, LB_SETCURSEL, 0, 0);
			SetFocus(GetDlgItem(dialog, c_idList));
			break;
		case Kind::CloseProgram:
			ListTasks(GetDlgItem(dialog, c_idTaskList));
			SetFocus(GetDlgItem(dialog, c_idTaskList));
			break;
		case Kind::Options:
		{
			const struct { UINT option; const wchar_t* name; } entries[] =
			{
				{ LC::LogonUISecurityOptions_Lock, L"Lock Computer" },
				{ LC::LogonUISecurityOptions_SwitchUser, L"Switch User" },
				{ LC::LogonUISecurityOptions_LogOff, L"Log Off" },
				{ LC::LogonUISecurityOptions_ChangePassword, L"Change Password" },
				{ LC::LogonUISecurityOptions_TaskManager, L"Task Manager" },
			};
			for (const auto& entry : entries)
			{
				if (!(screen->flags & entry.option))
					continue;
				LRESULT index = SendDlgItemMessageW(dialog, c_idList, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.name));
				SendDlgItemMessageW(dialog, c_idList, LB_SETITEMDATA, index, entry.option);
			}
			SendDlgItemMessageW(dialog, c_idList, LB_SETCURSEL, 0, 0);
			SetFocus(GetDlgItem(dialog, c_idList));
			break;
		}
		default:
			break;
		}
	}

	INT_PTR CALLBACK ShutDownProc(HWND dialog, UINT message, WPARAM wParam, LPARAM)
	{
		switch (message)
		{
		case WM_INITDIALOG:
			PrepareWindow(dialog);
			CheckRadioButton(dialog, c_idRadioShutDown, c_idRadioRestart, c_idRadioShutDown);
			return TRUE;
		case WM_COMMAND:
			if (LOWORD(wParam) == IDOK)
			{
				EndDialog(dialog, IsDlgButtonChecked(dialog, c_idRadioRestart) == BST_CHECKED
					? SHUTDOWN_RESTART : SHUTDOWN_POWEROFF);
				return TRUE;
			}
			if (LOWORD(wParam) == IDCANCEL)
			{
				EndDialog(dialog, 0);
				return TRUE;
			}
			break;
		}
		return FALSE;
	}

	// Asks as Windows 98 did, and returns true if the computer is going down
	bool AskShutDown(HWND owner)
	{
		Template form(L"Shut Down Windows", 200, 80);
		form.Add(Template::Static, 0, 10, 8, 180, 10, 0xFFFF, L"What do you want the computer to do?");
		form.Add(Template::Button, BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, 20, 24, 120, 10, c_idRadioShutDown, L"&Shut down");
		form.Add(Template::Button, BS_AUTORADIOBUTTON, 20, 38, 120, 10, c_idRadioRestart, L"&Restart");
		form.Add(Template::Button, BS_DEFPUSHBUTTON | WS_GROUP | WS_TABSTOP, 90, 58, 48, 14, IDOK, L"OK");
		form.Add(Template::Button, WS_TABSTOP, 144, 58, 48, 14, IDCANCEL, L"Cancel");

		INT_PTR how = DialogBoxIndirectParamW(HINST_THISCOMPONENT, form.Get(), owner, ShutDownProc, 0);
		CLogonFrame* frame = CLogonFrame::GetSingleton();
		if ((how != SHUTDOWN_RESTART && how != SHUTDOWN_POWEROFF) || !frame)
			return false;

		frame->ShutDownNow(static_cast<DWORD>(how) | SHUTDOWN_FORCE_SELF);
		return true;
	}

	INT_PTR CALLBACK DialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
	{
		auto screen = reinterpret_cast<Screen*>(GetWindowLongPtrW(dialog, DWLP_USER));

		switch (message)
		{
		case WM_INITDIALOG:
			SetWindowLongPtrW(dialog, DWLP_USER, lParam);
			g_dialog = dialog;
			PrepareWindow(dialog);
			InitDialog(dialog, reinterpret_cast<Screen*>(lParam));
			return FALSE; // the focus is set by InitDialog

		case WM_HELP:
			// F1 on Close Program reaches lock, switch user and the rest
			if (screen && screen->kind == Kind::CloseProgram)
			{
				EndDialog(dialog, c_resultOptions);
				return TRUE;
			}
			break;

		case WM_COMMAND:
		{
			if (!screen)
				break;
			const int id = LOWORD(wParam);

			if (screen->kind == Kind::Status)
				return TRUE; // nothing to press, Escape included

			if (screen->kind == Kind::Message)
			{
				// Escape with no Cancel button answers nothing
				if (id == IDCANCEL && !GetDlgItem(dialog, IDCANCEL))
					return TRUE;
				EndDialog(dialog, id);
				return TRUE;
			}

			if (screen->kind == Kind::CloseProgram)
			{
				if (id == IDOK) // End Task
				{
					HWND list = GetDlgItem(dialog, c_idTaskList);
					LRESULT index = SendMessageW(list, LB_GETCURSEL, 0, 0);
					if (index < 0)
						return TRUE;
					DWORD process = static_cast<DWORD>(SendMessageW(list, LB_GETITEMDATA, index, 0));
					if (MessageBoxW(dialog, L"End this program? Unsaved information in it will be lost.",
						L"Close Program", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
						return TRUE;
					if (!EndTaskAsUser(process))
						MessageBoxW(dialog, L"This program could not be ended.", L"Close Program", MB_OK | MB_ICONERROR);
					EndDialog(dialog, IDCANCEL);
					return TRUE;
				}
				if (id == c_idShutDown)
				{
					if (AskShutDown(dialog))
						EndDialog(dialog, IDCANCEL);
					return TRUE;
				}
				if (id == IDCANCEL)
				{
					EndDialog(dialog, IDCANCEL);
					return TRUE;
				}
				break;
			}

			if (screen->kind == Kind::Users)
			{
				if (id == c_idShutDown)
				{
					AskShutDown(dialog);
					return TRUE;
				}
				if (id == IDOK || (id == c_idList && HIWORD(wParam) == LBN_DBLCLK))
				{
					LRESULT index = SendDlgItemMessageW(dialog, c_idList, LB_GETCURSEL, 0, 0);
					if (index >= 0 && index < static_cast<LRESULT>(screen->tiles.size()))
					{
						screen->chosen = screen->tiles[index];
						EndDialog(dialog, IDOK);
					}
					return TRUE;
				}
				return id == IDCANCEL;
			}

			if (screen->kind == Kind::Options)
			{
				if (id == IDOK || (id == c_idList && HIWORD(wParam) == LBN_DBLCLK))
				{
					LRESULT index = SendDlgItemMessageW(dialog, c_idList, LB_GETCURSEL, 0, 0);
					if (index >= 0)
					{
						screen->option = static_cast<UINT>(SendDlgItemMessageW(dialog, c_idList, LB_GETITEMDATA, index, 0));
						EndDialog(dialog, IDOK);
					}
					return TRUE;
				}
				if (id == IDCANCEL)
				{
					EndDialog(dialog, IDCANCEL);
					return TRUE;
				}
				break;
			}

			// The three sign in screens
			if (id == IDOK)
			{
				if (screen->kind == Kind::Logon)
				{
					screen->typed = { Text(dialog, g_layout->password) };
					SetDlgItemTextW(dialog, g_layout->password, L"");
					if (screen->userNameField)
					{
						std::wstring name = Text(dialog, g_layout->userName);
						std::wstring domain = g_layout->domain ? Text(dialog, g_layout->domain) : L"";
						if (!domain.empty() && name.find_first_of(L"\\@") == std::wstring::npos)
							name = domain + L"\\" + name;
						screen->typedName = name;
					}
				}
				else if (screen->kind == Kind::ChangePassword)
				{
					screen->typed.clear();
					for (int field : c_changeIds)
					{
						screen->typed.push_back(Text(dialog, field));
						SetDlgItemTextW(dialog, field, L"");
					}
				}
				EndDialog(dialog, IDOK);
				return TRUE;
			}
			if (id == IDCANCEL)
			{
				EndDialog(dialog, IDCANCEL);
				return TRUE;
			}
			break;
		}
		}
		return FALSE;
	}

	void Queue(Screen&& screen);

	INT_PTR Show(Screen& screen, HWND owner)
	{
		const LPARAM param = reinterpret_cast<LPARAM>(&screen);

		switch (screen.kind)
		{
		case Kind::Logon:
			g_layout = ChooseLayout();
			return DialogBoxParamW(Mpr(), MAKEINTRESOURCEW(g_layout->dialog), owner, DialogProc, param);

		case Kind::ChangePassword:
			return DialogBoxParamW(Mpr(), MAKEINTRESOURCEW(c_dlgChangePassword), owner, DialogProc, param);

		case Kind::CloseProgram:
		{
			INT_PTR result = DialogBoxParamW(Kernel(), MAKEINTRESOURCEW(c_dlgCloseProgram), owner, DialogProc, param);
			if (result != -1)
				return result;
			screen.kind = Kind::Options; // no kernel98.dll
			return Show(screen, owner);
		}

		case Kind::Options:
		{
			Template form(L"Windows Security", 180, 100);
			form.Add(Template::ListBox, LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_BORDER | WS_TABSTOP, 7, 7, 166, 66, c_idList, L"");
			form.Add(Template::Button, BS_DEFPUSHBUTTON | WS_TABSTOP, 69, 80, 50, 14, IDOK, L"OK");
			form.Add(Template::Button, WS_TABSTOP, 123, 80, 50, 14, IDCANCEL, L"Cancel");
			return DialogBoxIndirectParamW(HINST_THISCOMPONENT, form.Get(), owner, DialogProc, param);
		}

		case Kind::Users:
		{
			Template form(L"Welcome to Windows", 220, 112);
			form.Add(Template::Static, 0, 7, 7, 206, 10, 0xFFFF, L"Select a user name to log on to Windows.");
			form.Add(Template::ListBox, LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_BORDER | WS_VSCROLL | WS_TABSTOP, 7, 20, 150, 84, c_idList, L"");
			form.Add(Template::Button, BS_DEFPUSHBUTTON | WS_TABSTOP, 163, 20, 50, 14, IDOK, L"OK");
			form.Add(Template::Button, WS_TABSTOP, 163, 38, 50, 14, c_idShutDown, L"&Shut Down");
			return DialogBoxIndirectParamW(HINST_THISCOMPONENT, form.Get(), owner, DialogProc, param);
		}

		case Kind::NoPassword:
		{
			Template form(L"Welcome to Windows", 200, 60);
			std::wstring text = L"Click OK to log on as " + screen.userName + L".";
			form.Add(Template::Static, SS_NOPREFIX, 10, 10, 180, 20, 0xFFFF, text.c_str());
			form.Add(Template::Button, BS_DEFPUSHBUTTON | WS_TABSTOP, 88, 38, 50, 14, IDOK, L"OK");
			form.Add(Template::Button, WS_TABSTOP, 143, 38, 50, 14, IDCANCEL, L"Cancel");
			return DialogBoxIndirectParamW(HINST_THISCOMPONENT, form.Get(), owner, DialogProc, param);
		}

		case Kind::Status:
		{
			Template form(L"Windows", 220, 40);
			form.Add(Template::Static, SS_CENTER | SS_NOPREFIX, 10, 14, 200, 20, 0xFFFF, screen.text.c_str());
			return DialogBoxIndirectParamW(HINST_THISCOMPONENT, form.Get(), owner, DialogProc, param);
		}

		case Kind::Message:
		{
			std::vector<std::pair<WORD, const wchar_t*>> buttons;
			switch (screen.flags & 0xF)
			{
			case MB_OKCANCEL: buttons = { { IDOK, L"OK" }, { IDCANCEL, L"Cancel" } }; break;
			case MB_YESNOCANCEL: buttons = { { IDYES, L"&Yes" }, { IDNO, L"&No" }, { IDCANCEL, L"Cancel" } }; break;
			case MB_YESNO: buttons = { { IDYES, L"&Yes" }, { IDNO, L"&No" } }; break;
			case 6: buttons = { { IDCANCEL, L"Cancel" } }; break;
			default: buttons = { { IDOK, L"OK" } }; break;
			}

			Template form(screen.caption.empty() ? L"Windows" : screen.caption.c_str(), 260, 110);
			form.Add(Template::Static, SS_NOPREFIX, 10, 10, 240, 72, 0xFFFF, screen.text.c_str());
			short x = static_cast<short>(130 - buttons.size() * 27);
			const size_t chosen = (screen.flags & MB_DEFBUTTON2) ? 1 : (screen.flags & MB_DEFBUTTON3) ? 2 : 0;
			for (size_t i = 0; i < buttons.size(); ++i, x += 54)
			{
				form.Add(Template::Button, (i == chosen ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON) | WS_TABSTOP,
					x, 88, 50, 14, buttons[i].first, buttons[i].second);
			}
			return DialogBoxIndirectParamW(HINST_THISCOMPONENT, form.Get(), owner, DialogProc, param);
		}

		default:
			return 0;
		}
	}

	void Act(Screen& screen, INT_PTR result, CLogonFrame* frame)
	{
		switch (screen.kind)
		{
		case Kind::Logon:
		case Kind::ChangePassword:
		case Kind::NoPassword:
			if (result == IDOK)
			{
				if (screen.userNameField)
					Put(screen.userNameField, screen.typedName);
				for (size_t i = 0; i < screen.typed.size() && i < screen.passwordFields.size(); ++i)
				{
					Put(screen.passwordFields[i], screen.typed[i]);
					SecureZeroMemory(&screen.typed[i][0], screen.typed[i].size() * sizeof(wchar_t));
				}
				LOG_IF_FAILED(screen.credential->Submit());
			}
			else if (!frame->CancelCredentialRequest())
			{
				// Nothing to cancel back to, offer the accounts and shut down
				Win98Dialog::ShowUserList();
			}
			break;

		case Kind::Users:
			for (CDUIUserTileElement* tile : CurrentTiles())
			{
				if (tile != screen.chosen)
					continue;
				if (tile->m_bTileZoomed)
					Win98Dialog::Request(tile);
				else
					frame->SelectTile(tile);
				break;
			}
			break;

		case Kind::Message:
			frame->AnswerMessage(static_cast<int>(result));
			break;

		case Kind::CloseProgram:
		case Kind::Options:
			if (result == c_resultOptions)
			{
				Screen options;
				options.kind = Kind::Options;
				options.flags = screen.flags;
				Queue(std::move(options));
			}
			else
			{
				LOG_IF_FAILED(frame->OnSecurityOptionSelected(result == IDOK && screen.option
					? static_cast<LC::LogonUISecurityOptions>(screen.option)
					: LC::LogonUISecurityOptions_Cancel));
			}
			break;

		default:
			break;
		}
	}

	void CALLBACK ShowPending(HWND, UINT, UINT_PTR, DWORD)
	{
		// An older dialog is still on its way out, try again on the next tick
		if (g_dialog)
			return;

		KillTimer(nullptr, g_timer);
		g_timer = 0;

		Screen screen = std::move(g_pending);
		g_pending = Screen();
		CLogonFrame* frame = CLogonFrame::GetSingleton();
		if (screen.kind == Kind::None || !frame || !frame->m_nativeHost)
			return;

		if (screen.kind == Kind::Users)
		{
			screen.tiles = CurrentTiles();
			if (screen.tiles.empty())
				return;
		}

		INT_PTR result = Show(screen, frame->m_nativeHost->GetHWND());
		g_dialog = nullptr;

		if (result == -1)
		{
			// A screen that cannot be shown must not leave the user with nothing
			frame->ShowDirectUI();
			return;
		}

		// 0 means Close() took it down, whatever replaced it carries on
		if (result != 0)
			Act(screen, result, frame);
	}

	void Queue(Screen&& screen)
	{
		g_pending = std::move(screen);
		if (!g_timer)
			g_timer = SetTimer(nullptr, 0, 50, ShowPending);
	}
}

bool Win98Dialog::Active()
{
	return Mpr() != nullptr;
}

void Win98Dialog::Request(CDUIUserTileElement* tile)
{
	if (!Active() || !tile || !tile->m_dataSourceCredential)
		return;

	Screen screen;
	screen.credential = tile->m_dataSourceCredential;
	screen.userName = TileName(tile);

	// The array holds the fields last to first
	bool other = false;
	for (int i = tile->fieldsArray.GetSize() - 1; i >= 0; --i)
	{
		CFieldWrapper* wrapper = nullptr;
		if (FAILED(tile->fieldsArray.GetAt(i, wrapper)) || !wrapper->m_dataSourceCredentialField)
			continue;

		LCPD::CredentialFieldKind kind = LCPD::CredentialFieldKind_StaticText;
		BOOLEAN hidden = FALSE;
		if (FAILED(wrapper->m_dataSourceCredentialField->get_Kind(&kind))
			|| FAILED(wrapper->m_dataSourceCredentialField->get_IsHidden(&hidden)) || hidden)
			continue;

		// Boxes to tick and lists to choose from have no classic screen yet
		if (kind == LCPD::CredentialFieldKind_ComboBox)
			other = true;
		if (kind != LCPD::CredentialFieldKind_EditText)
			continue;

		ComPtr<LCPD::ICredentialEditField> edit;
		BOOLEAN isPassword = FALSE;
		if (FAILED(wrapper->m_dataSourceCredentialField.As(&edit)) || FAILED(edit->get_IsPasswordField(&isPassword)))
			continue;

		if (isPassword)
			screen.passwordFields.push_back(edit);
		else
			screen.userNameField = edit;
	}

	const size_t count = screen.passwordFields.size();
	if (!other && count == 1)
		screen.kind = Kind::Logon;
	else if (!other && count == 3)
		screen.kind = Kind::ChangePassword;
	else if (!other && count == 0 && !screen.userNameField)
		screen.kind = Kind::NoPassword;
	else
	{
		// Better the DirectUI screen than no way to sign in
		Close();
		if (CLogonFrame* frame = CLogonFrame::GetSingleton())
			frame->ShowDirectUI();
		return;
	}

	Queue(std::move(screen));
}

void Win98Dialog::ShowUserList()
{
	if (!Active())
		return;
	Screen screen;
	screen.kind = Kind::Users;
	Queue(std::move(screen));
}

void Win98Dialog::ShowStatus(const wchar_t* text)
{
	if (!Active())
		return;
	Screen screen;
	screen.kind = Kind::Status;
	screen.text = text ? text : L"";
	Queue(std::move(screen));
}

void Win98Dialog::ShowMessage(const wchar_t* caption, const wchar_t* text, UINT flags)
{
	if (!Active())
		return;
	Screen screen;
	screen.kind = Kind::Message;
	screen.caption = caption ? caption : L"";
	screen.text = text ? text : L"";
	if (screen.text.empty())
		screen.text.swap(screen.caption);
	screen.flags = flags;
	Queue(std::move(screen));
}

void Win98Dialog::ShowSecurityOptions(UINT options)
{
	if (!Active())
		return;
	Screen screen;
	screen.kind = Kind::CloseProgram;
	screen.flags = options;
	Queue(std::move(screen));
}

void Win98Dialog::Close()
{
	g_pending = Screen();
	if (g_timer)
	{
		KillTimer(nullptr, g_timer);
		g_timer = 0;
	}
	if (g_dialog)
		EndDialog(g_dialog, 0);
}
