#pragma once

class CDUIUserTileElement;

// Windows 98's own logon dialogs, loaded as data from a copy of its mprserv.dll
// placed at %SystemRoot%\System32\mprserv98.dll. Without that file nothing here
// does anything and the normal screen is used. Both calls belong to the UI thread.
namespace Win98Dialog
{
	// Asks for the dialog to be shown for this tile, if it takes a password
	void Request(CDUIUserTileElement* tile);

	// Takes the dialog down, because the screen is moving on
	void Close();
}
