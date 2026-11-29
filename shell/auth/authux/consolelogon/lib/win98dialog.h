#pragma once

#include <string>

struct ClassicAccount;

// The dialogs of Windows 98's logon and shut down, using 98's own layouts when
// the files are there and the same layouts built here when not. They are loaded
// as data only:
//   %SystemRoot%\System32\mprserv98.dll   logon and change password (mprserv.dll)
//   %SystemRoot%\System32\kernel98.dll    Close Program (kernel32.dll)
//   %SystemRoot%\System32\shell98.dll     Shut Down Windows (shell32.dll)
// Every call belongs to the UI thread. A new screen replaces the previous one.
namespace Win98Dialog
{
	void ShowCredential(const ClassicAccount& account); // sign in with this account
	void ShowLogon();                                   // no account chosen yet
	// Signs in with what was already typed, asking again if that cannot be done
	void SignIn(const ClassicAccount& account, const std::wstring& name, const std::wstring& password);
	void ShowMessage(const wchar_t* caption, const wchar_t* text, UINT flags);
	void ShowCloseProgram();                            // Ctrl+Alt+Del

	// Takes the dialog down, because the screen is moving on
	void Close();
}
