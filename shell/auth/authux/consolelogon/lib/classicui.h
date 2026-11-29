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

// The logon screen: a plain window in the desktop colour, with each thing the
// sign in logic wants shown put up as a classic dialog (win98dialog.cpp).
// Everything here belongs to the UI thread.
class ClassicUI
{
public:
	static ClassicUI* Get();
	static HRESULT Create();
	static void Destroy();

	HWND Window() const { return m_window; }

	// Set by the sign in logic
	LC::LogonUIRequestReason m_currentReason{};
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
	const std::vector<ClassicAccount>& Accounts() const { return m_accounts; }
	int CurrentAccount() const { return m_current; }
	void ChooseAccount(size_t index);
	bool CanSwitchUser() const;
	void SwitchUser();
	bool CancelCredentialRequest();
	void AnswerMessage(int button);
	HRESULT AnswerSecurityOptions(LC::LogonUISecurityOptions option);
	void ShutDownNow(DWORD flags);

private:
	HWND m_window = nullptr;
	std::vector<ClassicAccount> m_accounts;
	int m_current = -1;

	std::unique_ptr<WI::AsyncDeferral<WI::CMarshaledInterfaceResult<LC::ILogonUISecurityOptionsResult>>> m_securityCompletion;
	std::unique_ptr<WI::AsyncDeferral<WI::CMarshaledInterfaceResult<LC::IMessageDisplayResult>>> m_messageCompletion;
};
