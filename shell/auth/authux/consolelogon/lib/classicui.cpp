#include "pch.h"
#include "classicui.h"

#include <WtsApi32.h>
#include <powrprof.h>
#include <uxtheme.h>

#include "logonguids.h"
#include "win98dialog.h"

#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "powrprof.lib")

using namespace Microsoft::WRL;

namespace
{
	ClassicUI* g_ui = nullptr;
	const wchar_t c_className[] = L"AuthUX98 Logon Window";

	const UINT_PTR c_unlockTimer = 1;

	LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		switch (message)
		{
		case WM_PAINT:
		{
			PAINTSTRUCT paint;
			HDC dc = BeginPaint(window, &paint);
			if (g_ui)
				g_ui->Paint(dc);
			EndPaint(window, &paint);
			return 0;
		}
		case WM_TIMER:
			if (wParam == c_unlockTimer && g_ui)
			{
				KillTimer(window, c_unlockTimer);
				g_ui->Unlock();
			}
			return 0;
		case WM_KEYDOWN:
		case WM_LBUTTONDOWN:
			if (g_ui)
				g_ui->Unlock();
			return 0;
		case WM_CLOSE:
			return 0;
		case WM_DISPLAYCHANGE:
			SetWindowPos(window, nullptr, 0, 0, LOWORD(lParam), HIWORD(lParam), SWP_NOZORDER | SWP_NOACTIVATE);
			InvalidateRect(window, nullptr, TRUE);
			return 0;
		}
		return DefWindowProcW(window, message, wParam, lParam);
	}

	bool EnableShutdownPrivilege()
	{
		HANDLE token = nullptr;
		if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES, &token))
			return false;

		TOKEN_PRIVILEGES privileges = { 1 };
		privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
		bool enabled = LookupPrivilegeValueW(nullptr, L"SeShutdownPrivilege", &privileges.Privileges[0].Luid)
			&& AdjustTokenPrivileges(token, FALSE, &privileges, 0, nullptr, nullptr)
			&& GetLastError() == ERROR_SUCCESS;
		CloseHandle(token);
		return enabled;
	}
}

ClassicUI* ClassicUI::Get()
{
	return g_ui;
}

HRESULT ClassicUI::Create()
{
	// Classic controls and window frames throughout this process
	SetThemeAppProperties(0);
	UseClassicEffects();

	WNDCLASSEXW windowClass = { sizeof(windowClass) };
	windowClass.lpfnWndProc = WindowProc;
	windowClass.hInstance = HINST_THISCOMPONENT;
	windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	windowClass.lpszClassName = c_className;
	if (!RegisterClassExW(&windowClass))
		RETURN_HR_IF(E_FAIL, GetLastError() != ERROR_CLASS_ALREADY_EXISTS);

	auto ui = std::make_unique<ClassicUI>();
	ui->m_window = CreateWindowExW(0, c_className, L"Windows Logon", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
		0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), nullptr, nullptr, HINST_THISCOMPONENT, nullptr);
	RETURN_LAST_ERROR_IF_NULL(ui->m_window);
	DisableTransitions(ui->m_window);

	ui->m_theme.Load();

	// Full path only, a picture is never taken from whatever folder is current
	WCHAR path[MAX_PATH] = {};
	GetSystemDirectoryW(path, ARRAYSIZE(path));
	wcscat_s(path, L"\\logow98.bmp");
	ui->m_shutdownPicture = static_cast<HBITMAP>(LoadImageW(nullptr, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE));

	SetForegroundWindow(ui->m_window);
	g_ui = ui.release();
	return S_OK;
}

void ClassicUI::Destroy()
{
	if (!g_ui)
		return;
	Win98Dialog::Close();
	DestroyWindow(g_ui->m_window);
	g_ui->ForgetTyped();
	if (g_ui->m_shutdownPicture)
		DeleteObject(g_ui->m_shutdownPicture);
	g_ui->m_theme.Unload();
	delete g_ui;
	g_ui = nullptr;
}

void ClassicUI::ClearAccounts()
{
	Win98Dialog::Close();
	m_securityCompletion.reset();
	m_accounts.clear();
	m_current = -1;
}

void ClassicUI::AddAccount(const ComPtr<LCPD::ICredential>& credential, const ComPtr<LCPD::IUser>& user, HSTRING name)
{
	const wchar_t* text = WindowsGetStringRawBuffer(name, nullptr);
	m_accounts.push_back({ credential, user, (text && *text) ? text : L"Other user" });
}

void ClassicUI::ShowAccounts()
{
	m_current = -1;
	m_state = {};
	SetBackdrop(L"", false);
	// Replaced straight away if an account gets chosen for the user
	Win98Dialog::ShowLogon();
}

HRESULT ClassicUI::ShowAccount(const ComPtr<LCPD::ICredential>& credential)
{
	for (size_t i = 0; i < m_accounts.size(); ++i)
	{
		if (m_accounts[i].credential.Get() != credential.Get())
			continue;
		m_current = static_cast<int>(i);
		if (!m_wantedAccount.empty() && m_wantedAccount == m_accounts[i].name)
			Win98Dialog::SignIn(m_accounts[i], m_wantedName, m_wantedPassword);
		else
			Win98Dialog::ShowCredential(m_accounts[i]);
		ForgetTyped();
		return S_OK;
	}
	RETURN_HR_MSG(E_FAIL, "no account for the selected credential");
}

// 98 had no lock screen, it asked for the password straight away. Asking is left
// a moment so the request for the lock has finished, and a key or click asks again
void ClassicUI::ShowLockedScreen()
{
	Win98Dialog::Close();
	m_securityCompletion.reset();
	m_state = {};
	SetBackdrop(L"", true);
	SetForegroundWindow(m_window);
	SetTimer(m_window, c_unlockTimer, 300, nullptr);
}

void ClassicUI::ShowStatusMessage(const wchar_t* message)
{
	Win98Dialog::Close();
	m_securityCompletion.reset();
	std::wstring text = message ? message : L"";

	// 98 showed no messages here. Progress is the exception, so that nobody turns
	// the computer off while updates are being installed
	if (text.find(L'%') == std::wstring::npos)
		text.clear();
	SetBackdrop(text, false);
}

void ClassicUI::SetBackdrop(const std::wstring& text, bool locked)
{
	m_text = text;
	m_locked = locked;
	KillTimer(m_window, c_unlockTimer);
	InvalidateRect(m_window, nullptr, TRUE);
}

void ClassicUI::Paint(HDC dc)
{
	RECT screen;
	GetClientRect(m_window, &screen);

	const bool goingDown = m_state == LC::LogonUIState_ShuttingDown || m_state == LC::LogonUIState_Restarting;
	const bool picture = goingDown && m_shutdownPicture;

	if (picture)
		FillRect(dc, &screen, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
	else
		m_theme.PaintBackground(dc, screen);

	if (picture)
	{
		// The 320 by 400 picture was made to fill a 4:3 screen
		BITMAP size = {};
		GetObjectW(m_shutdownPicture, sizeof(size), &size);
		int height = screen.bottom;
		int width = MulDiv(height, 4, 3);
		if (width > screen.right)
		{
			width = screen.right;
			height = MulDiv(width, 3, 4);
		}
		HDC memory = CreateCompatibleDC(dc);
		HGDIOBJ old = SelectObject(memory, m_shutdownPicture);
		SetStretchBltMode(dc, COLORONCOLOR);
		StretchBlt(dc, (screen.right - width) / 2, (screen.bottom - height) / 2, width, height,
			memory, 0, 0, size.bmWidth, size.bmHeight, SRCCOPY);
		SelectObject(memory, old);
		DeleteDC(memory);
	}

	if (!m_text.empty())
	{
		SetBkMode(dc, TRANSPARENT);
		SetTextColor(dc, RGB(255, 255, 255));
		HGDIOBJ old = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
		RECT area = { 0, screen.bottom * 3 / 4, screen.right, screen.bottom };
		DrawTextW(dc, m_text.c_str(), -1, &area, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
		SelectObject(dc, old);
	}
}

void ClassicUI::Unlock()
{
	if (m_locked && m_consoleUIManager.Get() && m_consoleUIManager->m_unlockTrigger.Get())
		LOG_IF_FAILED(m_consoleUIManager->m_unlockTrigger->TriggerUnlock());
}

void ClassicUI::ShowSecurityOptions(LC::LogonUISecurityOptions options,
	WI::AsyncDeferral<WI::CMarshaledInterfaceResult<LC::ILogonUISecurityOptionsResult>> completion)
{
	UNREFERENCED_PARAMETER(options); // Close Program offers none of them

	// As its warning says, Ctrl+Alt+Del a second time restarts the computer
	if (m_securityCompletion)
	{
		ShutDownNow(SHUTDOWN_RESTART | SHUTDOWN_FORCE_SELF);
		return;
	}

	m_securityCompletion = std::make_unique<decltype(completion)>(completion);
	m_state = {};
	SetBackdrop(L"", false);
	Win98Dialog::ShowCloseProgram();
}

void ClassicUI::DisplayLogonDialog(const wchar_t* caption, const wchar_t* message, UINT flags,
	WI::AsyncDeferral<WI::CMarshaledInterfaceResult<LC::IMessageDisplayResult>> completion)
{
	m_messageCompletion = std::make_unique<decltype(completion)>(completion);
	Win98Dialog::ShowMessage(caption, message, flags);
}

void ClassicUI::DisplayLogonDialog(const wchar_t* caption, const wchar_t* message, UINT flags)
{
	m_messageCompletion.reset();
	Win98Dialog::ShowMessage(caption, message, flags);
}

static bool SameName(const ClassicAccount& account, const std::wstring& typed)
{
	if (_wcsicmp(account.name.c_str(), typed.c_str()) == 0)
		return true;
	if (!account.user.Get())
		return false;

	Wrappers::HString qualified;
	if (FAILED(account.user->get_QualifiedUsername(qualified.ReleaseAndGetAddressOf())))
		return false;
	const wchar_t* full = qualified.GetRawBuffer(nullptr);
	if (!full)
		return false;
	// Either "computer\name" or the name on its own
	const wchar_t* slash = wcsrchr(full, L'\\');
	return _wcsicmp(full, typed.c_str()) == 0 || (slash && _wcsicmp(slash + 1, typed.c_str()) == 0);
}

bool ClassicUI::SignInAs(const std::wstring& name, const std::wstring& password)
{
	if (name.empty() || !m_consoleUIManager.Get())
		return false;

	int found = -1;
	for (size_t i = 0; i < m_accounts.size() && found < 0; ++i)
	{
		if (m_accounts[i].user.Get() && SameName(m_accounts[i], name))
			found = static_cast<int>(i);
	}
	// A name not listed can still be typed into the method that takes names
	for (size_t i = 0; i < m_accounts.size() && found < 0; ++i)
	{
		if (!m_accounts[i].user.Get())
			found = static_cast<int>(i);
	}
	if (found < 0)
		return false;

	// A locked computer changes user by going back to the logon screen
	if (CanSwitchUser() && found != m_current)
	{
		SwitchUser();
		return true;
	}

	const ClassicAccount account = m_accounts[found];

	// Choosing the account already chosen changes nothing, so sign in now
	if (found == m_current)
	{
		Win98Dialog::SignIn(account, name, password);
		return true;
	}

	ForgetTyped();
	m_wantedAccount = account.name;
	m_wantedName = name;
	m_wantedPassword = password;

	ComPtr<IInspectable> chosen;
	if (account.user.Get())
		LOG_IF_FAILED(account.user.As(&chosen));
	else
		LOG_IF_FAILED(account.credential.As(&chosen));
	LOG_IF_FAILED(m_consoleUIManager->m_credProvDataModel->put_SelectedUserOrV1Credential(chosen.Get()));
	return true;
}

void ClassicUI::ForgetTyped()
{
	if (!m_wantedPassword.empty())
		SecureZeroMemory(&m_wantedPassword[0], m_wantedPassword.size() * sizeof(wchar_t));
	m_wantedPassword.clear();
	m_wantedName.clear();
	m_wantedAccount.clear();
}

bool ClassicUI::CanSwitchUser() const
{
	return m_currentReason == LC::LogonUIRequestReason_LogonUIUnlock && !GetSystemMetrics(SM_REMOTESESSION);
}

void ClassicUI::SwitchUser()
{
	if (!CanSwitchUser() || !m_consoleUIManager.Get())
		return;

	ComPtr<LogonViewManager> manager = m_consoleUIManager;
	LOG_IF_FAILED(BeginInvoke(manager->m_Dispatcher.Get(), [manager]() -> void
	{
		if (SUCCEEDED(manager->m_userSettingManager->put_IsLockScreenAllowed(FALSE)))
			WTSDisconnectSession(nullptr, WTS_CURRENT_SESSION, FALSE);
	}));
}

// Cancels a request for credentials made by a running program, if that is why
// the screen is up
bool ClassicUI::CancelCredentialRequest()
{
	if (m_currentReason != LC::LogonUIRequestReason_LogonUIChange)
		return false;

	if (m_consoleUIManager.Get() && m_consoleUIManager->m_requestCredentialsComplete.get())
	{
		ComPtr<LogonViewManager> manager = m_consoleUIManager;
		LOG_IF_FAILED(BeginInvoke(manager->m_Dispatcher.Get(), [manager]() -> void
		{
			manager->m_requestCredentialsComplete->Complete(HRESULT_FROM_WIN32(ERROR_CANCELLED));
			manager->ClearCredentialStateUIThread();
			manager->m_requestCredentialsComplete.reset();
		}));
	}
	return true;
}

// The button numbers are the ones LogonUI expects: OK, Cancel, Yes and No
void ClassicUI::AnswerMessage(int button)
{
	if (!m_messageCompletion)
	{
		if (m_consoleUIManager.Get())
			LOG_IF_FAILED(m_consoleUIManager->ShowCredentialView());
		return;
	}

	auto completion = std::move(m_messageCompletion);
	auto answer = [&]() -> HRESULT
	{
		ComPtr<LC::IMessageDisplayResultFactory> factory;
		RETURN_IF_FAILED(WF::GetActivationFactory(
			Wrappers::HStringReference(RuntimeClass_Windows_Internal_UI_Logon_Controller_MessageDisplayResult).Get(), &factory));

		ComPtr<LC::IMessageDisplayResult> result;
		RETURN_IF_FAILED(factory->CreateMessageDisplayResult(button, &result));
		RETURN_IF_FAILED(completion->GetResult().Set(result.Get()));
		completion->Complete(S_OK);
		return S_OK;
	};
	LOG_IF_FAILED(answer());
}

HRESULT ClassicUI::AnswerSecurityOptions(LC::LogonUISecurityOptions option)
{
	if (!m_securityCompletion)
		return S_FALSE;
	auto completion = std::move(m_securityCompletion);

	ComPtr<LC::ILogonUISecurityOptionsResultFactory> factory;
	RETURN_IF_FAILED(WF::GetActivationFactory(
		Wrappers::HStringReference(RuntimeClass_Windows_Internal_UI_Logon_Controller_LogonUISecurityOptionsResult).Get(), &factory));

	ComPtr<LC::ILogonUISecurityOptionsResult> result;
	RETURN_IF_FAILED(factory->CreateSecurityOptionsResult(option, LC::LogonUIShutdownChoice_None, &result));
	RETURN_IF_FAILED(completion->GetResult().Set(result.Get()));
	completion->Complete(S_OK);
	return S_OK;
}

void ClassicUI::ShutDownNow(DWORD flags)
{
	if (EnableShutdownPrivilege())
		LOG_IF_WIN32_ERROR(InitiateShutdownW(nullptr, nullptr, 0, flags, 0));
}

void ClassicUI::StandBy()
{
	if (EnableShutdownPrivilege())
		LOG_LAST_ERROR_IF(!SetSuspendState(FALSE, FALSE, FALSE));
}

// The name 98 filled in for you, the last one that was typed
std::wstring ClassicUI::LastUser()
{
	WCHAR name[256] = {};
	DWORD size = sizeof(name);
	RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\AuthUX", L"LastUser", RRF_RT_REG_SZ, nullptr, name, &size);
	return name;
}

void ClassicUI::SignInReported(bool succeeded)
{
	if (succeeded && !m_typedName.empty())
	{
		LOG_IF_WIN32_ERROR(RegSetKeyValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\AuthUX", L"LastUser", REG_SZ,
			m_typedName.c_str(), static_cast<DWORD>((m_typedName.size() + 1) * sizeof(wchar_t))));
	}
	if (!m_typedName.empty())
		SecureZeroMemory(&m_typedName[0], m_typedName.size() * sizeof(wchar_t));
	m_typedName.clear();
}

// "Shutdown: Allow system to be shut down without having to log on"
bool ClassicUI::CanShutDownFromLogon() const
{
	DWORD allowed = 1;
	DWORD size = sizeof(allowed);
	RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System",
		L"ShutdownWithoutLogon", RRF_RT_REG_DWORD, nullptr, &allowed, &size);
	return allowed != 0;
}
