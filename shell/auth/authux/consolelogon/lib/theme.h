#pragma once

#include "pch.h"

// The logon screen's own colours and wallpaper, for when nobody's are loaded.
// Used when HKLM\SOFTWARE\AuthUX has the DWORD CustomTheme set, and read from
// where Windows keeps them for the logon screen:
//   HKU\.DEFAULT\Control Panel\Colors    "r g b" strings
//   HKU\.DEFAULT\Control Panel\Desktop   Wallpaper, WallpaperStyle, TileWallpaper
// Without it the background is 98's teal and the colours are left alone.
class Theme
{
public:
	void Load();
	void Unload();
	void PaintBackground(HDC dc, const RECT& screen) const;

private:
	COLORREF m_background = RGB(0, 128, 128);
	HBITMAP m_wallpaper = nullptr;
	int m_style = 0; // WallpaperStyle
	bool m_tile = false;
};
