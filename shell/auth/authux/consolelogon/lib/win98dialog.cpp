#include "pch.h"
#include "win98dialog.h"

#include <uxtheme.h>

#include "logonframe.h"
#include "usertileelement.h"

#pragma comment(lib, "uxtheme.lib")

using namespace Microsoft::WRL;

namespace
{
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

	struct Request98
	{
		ComPtr<LCPD::ICredential> credential;
		ComPtr<LCPD::ICredentialEditField> userNameField; // only "Other user" has one
		ComPtr<LCPD::ICredentialEditField> passwordField;
		Microsoft::WRL::Wrappers::HString displayName;
	};

	Request98 g_pending;
	UINT_PTR g_timer = 0;
	HWND g_dialog = nullptr;
	const Layout* g_layout = nullptr;

	HMODULE Resources()
	{
		static HMODULE module = LoadLibraryExW(L"mprserv98.dll", nullptr,
			LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_SEARCH_SYSTEM32);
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

	BOOL CALLBACK UseClassicControls(HWND child, LPARAM)
	{
		SetWindowTheme(child, L" ", L" ");
		return TRUE;
	}

	void ShowNormalScreen(bool show)
	{
		CLogonFrame* frame = CLogonFrame::GetSingleton();
		if (frame && frame->m_Window)
			frame->m_Window->SetVisible(show);
	}

	void Submit(HWND dialog, Request98* request)
	{
		WCHAR password[128] = {};
		GetDlgItemTextW(dialog, g_layout->password, password, ARRAYSIZE(password));

		if (request->userNameField)
		{
			WCHAR name[256] = {};
			GetDlgItemTextW(dialog, g_layout->userName, name, ARRAYSIZE(name));

			WCHAR domain[256] = {};
			if (g_layout->domain)
				GetDlgItemTextW(dialog, g_layout->domain, domain, ARRAYSIZE(domain));

			WCHAR qualified[520] = {};
			if (domain[0] && !wcschr(name, L'\\') && !wcschr(name, L'@'))
				swprintf_s(qualified, L"%s\\%s", domain, name);
			else
				wcscpy_s(qualified, name);

			Microsoft::WRL::Wrappers::HString value;
			LOG_IF_FAILED(value.Set(qualified));
			LOG_IF_FAILED(request->userNameField->put_Content(value.Get()));
		}

		{
			Microsoft::WRL::Wrappers::HString value;
			LOG_IF_FAILED(value.Set(password));
			LOG_IF_FAILED(request->passwordField->put_Content(value.Get()));
		}
		SecureZeroMemory(password, sizeof(password));
		SetDlgItemTextW(dialog, g_layout->password, L"");

		LOG_IF_FAILED(request->credential->Submit());
	}

	INT_PTR CALLBACK DialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
	{
		auto request = reinterpret_cast<Request98*>(GetWindowLongPtrW(dialog, DWLP_USER));

		switch (message)
		{
		case WM_INITDIALOG:
		{
			SetWindowLongPtrW(dialog, DWLP_USER, lParam);
			request = reinterpret_cast<Request98*>(lParam);
			g_dialog = dialog;

			SetWindowTheme(dialog, L" ", L" ");
			EnumChildWindows(dialog, UseClassicControls, 0);

			// 98 gives the network dialog its own icon, the other two share one
			HICON icon = static_cast<HICON>(LoadImageW(Resources(),
				MAKEINTRESOURCEW(g_layout->dialog == 1 ? 121 : 120), IMAGE_ICON, 32, 32, LR_SHARED));
			if (icon)
				SendDlgItemMessageW(dialog, c_idIcon, STM_SETICON, reinterpret_cast<WPARAM>(icon), 0);

			for (int id : g_layout->unused)
			{
				if (id)
					ShowWindow(GetDlgItem(dialog, id), SW_HIDE);
			}

			SetDlgItemTextW(dialog, g_layout->userName, request->displayName.GetRawBuffer(nullptr));
			SendDlgItemMessageW(dialog, g_layout->userName, EM_SETREADONLY, !request->userNameField, 0);
			if (request->userNameField)
				SetDlgItemTextW(dialog, g_layout->userName, L"");
			if (g_layout->domain)
				EnableWindow(GetDlgItem(dialog, g_layout->domain), !!request->userNameField);
			SendDlgItemMessageW(dialog, g_layout->password, EM_LIMITTEXT, 127, 0);

			RECT rc;
			GetWindowRect(dialog, &rc);
			SetWindowPos(dialog, nullptr,
				(GetSystemMetrics(SM_CXSCREEN) - (rc.right - rc.left)) / 2,
				(GetSystemMetrics(SM_CYSCREEN) - (rc.bottom - rc.top)) / 2,
				0, 0, SWP_NOSIZE | SWP_NOZORDER);

			SetForegroundWindow(dialog);
			SetFocus(GetDlgItem(dialog, request->userNameField ? g_layout->userName : g_layout->password));
			return FALSE; // the focus was set above
		}

		case WM_COMMAND:
			if (LOWORD(wParam) == IDOK && request)
			{
				// A failure brings the screen back with a new request
				EndDialog(dialog, IDOK);
				Submit(dialog, request);
				return TRUE;
			}
			if (LOWORD(wParam) == IDCANCEL)
			{
				// Falls back to the normal screen, which has shut down,
				// switch user and the other ways to sign in
				EndDialog(dialog, IDCANCEL);
				return TRUE;
			}
			break;
		}
		return FALSE;
	}

	void CALLBACK ShowPending(HWND, UINT, UINT_PTR, DWORD)
	{
		// An older dialog is still on its way out, try again on the next tick
		if (g_dialog)
			return;

		KillTimer(nullptr, g_timer);
		g_timer = 0;

		Request98 request = std::move(g_pending);
		g_pending = Request98();
		CLogonFrame* frame = CLogonFrame::GetSingleton();
		if (!request.credential || !frame || !frame->m_nativeHost)
			return;

		g_layout = ChooseLayout();
		ShowNormalScreen(false);
		INT_PTR result = DialogBoxParamW(Resources(), MAKEINTRESOURCEW(g_layout->dialog),
			frame->m_nativeHost->GetHWND(), DialogProc, reinterpret_cast<LPARAM>(&request));
		g_dialog = nullptr;

		// 0 means Close() took it down, the screen then looks after itself
		if (result != 0)
			ShowNormalScreen(true);
	}
}

void Win98Dialog::Request(CDUIUserTileElement* tile)
{
	if (!tile || !tile->m_dataSourceCredential || !Resources())
		return;

	Request98 request;
	request.credential = tile->m_dataSourceCredential;

	int passwordFields = 0;
	for (int i = 0; i < tile->fieldsArray.GetSize(); ++i)
	{
		CFieldWrapper* wrapper = nullptr;
		if (FAILED(tile->fieldsArray.GetAt(i, wrapper)) || !wrapper->m_dataSourceCredentialField)
			continue;

		LCPD::CredentialFieldKind kind = LCPD::CredentialFieldKind_StaticText;
		BOOLEAN hidden = FALSE;
		if (FAILED(wrapper->m_dataSourceCredentialField->get_Kind(&kind)) || kind != LCPD::CredentialFieldKind_EditText)
			continue;
		if (FAILED(wrapper->m_dataSourceCredentialField->get_IsHidden(&hidden)) || hidden)
			continue;

		ComPtr<LCPD::ICredentialEditField> edit;
		BOOLEAN isPassword = FALSE;
		if (FAILED(wrapper->m_dataSourceCredentialField.As(&edit)) || FAILED(edit->get_IsPasswordField(&isPassword)))
			continue;

		if (isPassword)
		{
			++passwordFields;
			request.passwordField = edit;
		}
		else
		{
			request.userNameField = edit;
		}
	}

	// Anything but one password box, such as changing it, keeps the normal screen
	if (passwordFields != 1)
		return;

	if (tile->m_dataSourceUser)
		LOG_IF_FAILED(tile->m_dataSourceUser->get_DisplayName(request.displayName.ReleaseAndGetAddressOf()));

	g_pending = std::move(request);
	if (!g_timer)
		g_timer = SetTimer(nullptr, 0, 50, ShowPending);
}

void Win98Dialog::Close()
{
	g_pending = Request98();
	if (g_timer)
	{
		KillTimer(nullptr, g_timer);
		g_timer = 0;
	}
	if (g_dialog)
		EndDialog(g_dialog, 0);
}
