#pragma once

#include "pch.h"

#include <memory>
#include <string>
#include <vector>

#include "logonviewmanager.h"

// One account, or a sign in method that belongs to no account, on the logon screen
struct ClassicAccount
{
	Microsoft::WRL::ComPtr<LCPD::ICredential> credential;
	Microsoft::WRL::ComPtr<LCPD::IUser> user;
	std::wstring name;
};

// The logon screen: a window showing 98's desktop colour or shut down picture,
// with its dialogs on top (win98dialog.cpp). As on 98 there is no account list
// and no status box. Everything here belongs to the UI thread.
class ClassicUI
{
public:
	static ClassicUI* Get();
	static HRESULT Create();
	static void Destroy();

	HWND Window() const { return m_window; }

	// Set by the sign in logic
	LC::LogonUIRequestReason m_currentReason{};
	LC::LogonUIState m_state{};
	Microsoft::WRL::ComPtr<LogonViewManager> m_consoleUIManager;

	void ClearAccounts();
	void AddAccount(const Microsoft::WRL::ComPtr<LCPD::ICredential>& credential,
		const Microsoft::WRL::ComPtr<LCPD::IUser>& user, HSTRING name);
	void ShowAccounts();
	HRESULT ShowAccount(const Microsoft::WRL::ComPtr<LCPD::ICredential>& credential);

	void ShowLockedScreen();
	void ShowStatusMessage(const wchar_t* message);
	void ShowSecurityOptions(LC::LogonUISecurityOptions options,
		WI::AsyncDeferral<WI::CMarshaledInterfaceResult<LC::ILogonUISecurityOptionsResult>> completion);
	void DisplayLogonDialog(const wchar_t* caption, const wchar_t* message, UINT flags,
		WI::AsyncDeferral<WI::CMarshaledInterfaceResult<LC::IMessageDisplayResult>> completion);
	void DisplayLogonDialog(const wchar_t* caption, const wchar_t* message, UINT flags);

	// What the dialogs report back
	// Signs in the account with this name. False if there is none
	bool SignInAs(const std::wstring& name, const std::wstring& password);
	bool CanSwitchUser() const;
	void SwitchUser();
	bool CancelCredentialRequest();
	void AnswerMessage(int button);
	HRESULT AnswerSecurityOptions(LC::LogonUISecurityOptions option);
	void ShutDownNow(DWORD flags);
	void StandBy();

	// What the window does
	void Paint(HDC dc);
	void Unlock();
	void RevealText();

private:
	HWND m_window = nullptr;
	std::vector<ClassicAccount> m_accounts;
	int m_current = -1;

	// Text drawn on the bare screen, only once there has been a wait worth explaining
	std::wstring m_text;
	bool m_textShown = false;
	bool m_locked = false;
	HBITMAP m_shutdownPicture = nullptr; // %SystemRoot%\System32\logow98.bmp

	// Typed on the logon dialog for an account still being switched to
	std::wstring m_wantedAccount;
	std::wstring m_wantedName;
	std::wstring m_wantedPassword;

	void SetBackdrop(const std::wstring& text, bool locked, UINT revealAfter);
	void ForgetTyped();

	std::unique_ptr<WI::AsyncDeferral<WI::CMarshaledInterfaceResult<LC::ILogonUISecurityOptionsResult>>> m_securityCompletion;
	std::unique_ptr<WI::AsyncDeferral<WI::CMarshaledInterfaceResult<LC::IMessageDisplayResult>>> m_messageCompletion;
};
