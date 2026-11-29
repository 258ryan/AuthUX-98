#include "pch.h"
#include "classicui.h"

#include <WtsApi32.h>
#include <powrprof.h>
#include <uxtheme.h>

#include "logonguids.h"
#include "win98dialog.h"

#pragma comment(lib, "uxtheme.lib")

using namespace Microsoft::WRL;

namespace
{
	ClassicUI* g_ui = nullptr;
	const wchar_t c_className[] = L"AuthUX98 Logon Window";

	LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
	{
		switch (message)
		{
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

	WNDCLASSEXW windowClass = { sizeof(windowClass) };
	windowClass.lpfnWndProc = WindowProc;
	windowClass.hInstance = HINST_THISCOMPONENT;
	windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
	windowClass.hbrBackground = CreateSolidBrush(RGB(0, 128, 128)); // Windows 98's desktop
	windowClass.lpszClassName = c_className;
	if (!RegisterClassExW(&windowClass))
		RETURN_HR_IF(E_FAIL, GetLastError() != ERROR_CLASS_ALREADY_EXISTS);

	auto ui = std::make_unique<ClassicUI>();
	ui->m_window = CreateWindowExW(0, c_className, L"Windows Logon", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN,
		0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), nullptr, nullptr, HINST_THISCOMPONENT, nullptr);
	RETURN_LAST_ERROR_IF_NULL(ui->m_window);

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
	delete g_ui;
	g_ui = nullptr;
}

void ClassicUI::ClearAccounts()
{
	Win98Dialog::Close();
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
	// Replaced straight away if an account gets chosen for the user
	Win98Dialog::ShowUserList();
}

HRESULT ClassicUI::ShowAccount(const ComPtr<LCPD::ICredential>& credential)
{
	for (size_t i = 0; i < m_accounts.size(); ++i)
	{
		if (m_accounts[i].credential.Get() != credential.Get())
			continue;
		m_current = static_cast<int>(i);
		Win98Dialog::ShowCredential(m_accounts[i]);
		return S_OK;
	}
	RETURN_HR_MSG(E_FAIL, "no account for the selected credential");
}

void ClassicUI::ShowLockedScreen()
{
	const UINT id = m_currentReason == LC::LogonUIRequestReason_LogonUIUnlock ? 12002 : 12007;
	WCHAR text[256] = {};
	LoadStringW(HINST_THISCOMPONENT, id, text, ARRAYSIZE(text));
	Win98Dialog::ShowStatus(text);
}

void ClassicUI::ShowStatusMessage(const wchar_t* message)
{
	Win98Dialog::ShowStatus(message);
}

void ClassicUI::ShowSecurityOptions(LC::LogonUISecurityOptions options,
	WI::AsyncDeferral<WI::CMarshaledInterfaceResult<LC::ILogonUISecurityOptionsResult>> completion)
{
	m_securityCompletion = std::make_unique<decltype(completion)>(completion);
	Win98Dialog::ShowSecurityOptions(static_cast<UINT>(options));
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

void ClassicUI::ChooseAccount(size_t index)
{
	if (index >= m_accounts.size() || !m_consoleUIManager.Get())
		return;

	const ClassicAccount account = m_accounts[index];

	// Choosing the account already chosen changes nothing, so just ask again
	if (static_cast<int>(index) == m_current)
	{
		Win98Dialog::ShowCredential(account);
		return;
	}

	ComPtr<IInspectable> chosen;
	if (account.user.Get())
		LOG_IF_FAILED(account.user.As(&chosen));
	else
		LOG_IF_FAILED(account.credential.As(&chosen));
	LOG_IF_FAILED(m_consoleUIManager->m_credProvDataModel->put_SelectedUserOrV1Credential(
		account.user.Get() ? static_cast<IInspectable*>(account.user.Get()) : chosen.Get()));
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
