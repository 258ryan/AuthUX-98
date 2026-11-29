#pragma once

class CDUIUserTileElement;

// Shows every logon screen as a classic dialog, using Windows 98's own layouts
// where it had one. Resources come from copies of Windows 98 files that are
// loaded as data only:
//   %SystemRoot%\System32\mprserv98.dll   logon and change password (mprserv.dll)
//   %SystemRoot%\System32\kernel98.dll    Close Program (kernel32.dll)
// Without mprserv98.dll nothing here is used and the DirectUI screen shows.
// Every call belongs to the UI thread. A new screen replaces the previous one.
namespace Win98Dialog
{
	bool Active();

	void Request(CDUIUserTileElement* tile);   // sign in with this account
	void ShowUserList();
	void ShowStatus(const wchar_t* text);
	void ShowMessage(const wchar_t* caption, const wchar_t* text, UINT flags);
	void ShowSecurityOptions(UINT options);    // Ctrl+Alt+Del

	// Takes the dialog down, because the screen is moving on
	void Close();
}
