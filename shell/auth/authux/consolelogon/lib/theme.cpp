#include "pch.h"
#include "theme.h"

#include <WtsApi32.h>
#include <dwmapi.h>

#include <cstdio>
#include <string>

#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace
{
	const wchar_t c_colors[] = L".DEFAULT\\Control Panel\\Colors";
	const wchar_t c_desktop[] = L".DEFAULT\\Control Panel\\Desktop";

	// The value names of Control Panel\Colors
	struct SystemColor
	{
		const wchar_t* name;
		int index;
	};

	const SystemColor c_systemColors[] =
	{
		{ L"ActiveBorder", COLOR_ACTIVEBORDER },
		{ L"ActiveTitle", COLOR_ACTIVECAPTION },
		{ L"AppWorkspace", COLOR_APPWORKSPACE },
		{ L"Background", COLOR_BACKGROUND },
		{ L"ButtonAlternateFace", 25 },
		{ L"ButtonDkShadow", COLOR_3DDKSHADOW },
		{ L"ButtonFace", COLOR_BTNFACE },
		{ L"ButtonHilight", COLOR_BTNHIGHLIGHT },
		{ L"ButtonLight", COLOR_3DLIGHT },
		{ L"ButtonShadow", COLOR_BTNSHADOW },
		{ L"ButtonText", COLOR_BTNTEXT },
		{ L"GradientActiveTitle", COLOR_GRADIENTACTIVECAPTION },
		{ L"GradientInactiveTitle", COLOR_GRADIENTINACTIVECAPTION },
		{ L"GrayText", COLOR_GRAYTEXT },
		{ L"Hilight", COLOR_HIGHLIGHT },
		{ L"HilightText", COLOR_HIGHLIGHTTEXT },
		{ L"HotTrackingColor", COLOR_HOTLIGHT },
		{ L"InactiveBorder", COLOR_INACTIVEBORDER },
		{ L"InactiveTitle", COLOR_INACTIVECAPTION },
		{ L"InactiveTitleText", COLOR_INACTIVECAPTIONTEXT },
		{ L"InfoText", COLOR_INFOTEXT },
		{ L"InfoWindow", COLOR_INFOBK },
		{ L"Menu", COLOR_MENU },
		{ L"MenuBar", COLOR_MENUBAR },
		{ L"MenuHilight", COLOR_MENUHILIGHT },
		{ L"MenuText", COLOR_MENUTEXT },
		{ L"Scrollbar", COLOR_SCROLLBAR },
		{ L"TitleText", COLOR_CAPTIONTEXT },
		{ L"Window", COLOR_WINDOW },
		{ L"WindowFrame", COLOR_WINDOWFRAME },
		{ L"WindowText", COLOR_WINDOWTEXT },
	};

	std::wstring ReadString(const wchar_t* key, const wchar_t* value)
	{
		WCHAR buffer[MAX_PATH] = {};
		DWORD size = sizeof(buffer);
		if (RegGetValueW(HKEY_USERS, key, value, RRF_RT_REG_SZ, nullptr, buffer, &size) != ERROR_SUCCESS)
			return L"";
		return buffer;
	}

	bool ReadColor(const wchar_t* name, COLORREF& color)
	{
		unsigned int red = 0, green = 0, blue = 0;
		if (swscanf_s(ReadString(c_colors, name).c_str(), L"%u %u %u", &red, &green, &blue) != 3
			|| red > 255 || green > 255 || blue > 255)
			return false;
		color = RGB(red, green, blue);
		return true;
	}

	// System colours are shared by the whole session. While someone is signed
	// in, for example when locked, theirs are loaded and must be left as they are
	bool NobodySignedIn()
	{
		LPWSTR name = nullptr;
		DWORD size = 0;
		if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSUserName, &name, &size))
			return false;
		const bool nobody = !name || !*name;
		WTSFreeMemory(name);
		return nobody;
	}

	void ApplyColors()
	{
		int indexes[ARRAYSIZE(c_systemColors)];
		COLORREF colors[ARRAYSIZE(c_systemColors)];
		int count = 0;
		for (const SystemColor& entry : c_systemColors)
		{
			if (ReadColor(entry.name, colors[count]))
				indexes[count++] = entry.index;
		}
		if (count)
			LOG_IF_WIN32_BOOL_FALSE(SetSysColors(count, indexes, colors));
	}
}

void UseClassicEffects()
{
	// These belong to the whole session, so a signed in user's are left alone
	if (!NobodySignedIn())
		return;

	ANIMATIONINFO animation = { sizeof(animation), 0 };
	LOG_IF_WIN32_BOOL_FALSE(SystemParametersInfoW(SPI_SETANIMATION, sizeof(animation), &animation, 0));
	LOG_IF_WIN32_BOOL_FALSE(SystemParametersInfoW(SPI_SETFONTSMOOTHING, FALSE, nullptr, 0));

	// Each of these takes FALSE in place of the pointer
	const UINT off[] =
	{
		SPI_SETCLIENTAREAANIMATION,
		SPI_SETCOMBOBOXANIMATION,
		SPI_SETCURSORSHADOW,
		SPI_SETDROPSHADOW,
		SPI_SETFLATMENU,
		SPI_SETLISTBOXSMOOTHSCROLLING,
		SPI_SETMENUANIMATION,
		SPI_SETSELECTIONFADE,
		SPI_SETTOOLTIPANIMATION,
	};
	for (UINT setting : off)
		LOG_IF_WIN32_BOOL_FALSE(SystemParametersInfoW(setting, 0, nullptr, 0));
}

void DisableTransitions(HWND window)
{
	const BOOL disabled = TRUE;
	LOG_IF_FAILED(DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &disabled, sizeof(disabled)));
}

void Theme::Load()
{
	DWORD custom = 0;
	DWORD size = sizeof(custom);
	RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\AuthUX", L"CustomTheme", RRF_RT_REG_DWORD, nullptr, &custom, &size);
	if (!custom)
		return;

	if (NobodySignedIn())
		ApplyColors();

	ReadColor(L"Background", m_background);
	m_style = _wtoi(ReadString(c_desktop, L"WallpaperStyle").c_str());
	m_tile = _wtoi(ReadString(c_desktop, L"TileWallpaper").c_str()) != 0;

	// A bitmap on a local drive only. This runs as SYSTEM, which should not be
	// reading from the network or from whatever folder is current
	const std::wstring path = ReadString(c_desktop, L"Wallpaper");
	if (path.size() > 3 && path[1] == L':' && path[2] == L'\\')
	{
		m_wallpaper = static_cast<HBITMAP>(LoadImageW(nullptr, path.c_str(), IMAGE_BITMAP, 0, 0,
			LR_LOADFROMFILE | LR_CREATEDIBSECTION));
	}
}

void Theme::Unload()
{
	if (m_wallpaper)
		DeleteObject(m_wallpaper);
	m_wallpaper = nullptr;
}

void Theme::PaintBackground(HDC dc, const RECT& screen) const
{
	HBRUSH brush = CreateSolidBrush(m_background);
	FillRect(dc, &screen, brush);
	DeleteObject(brush);

	BITMAP size = {};
	if (!m_wallpaper || !GetObjectW(m_wallpaper, sizeof(size), &size) || size.bmWidth <= 0 || size.bmHeight <= 0)
		return;

	HDC memory = CreateCompatibleDC(dc);
	if (!memory)
		return;
	HGDIOBJ old = SelectObject(memory, m_wallpaper);

	if (m_tile)
	{
		for (int y = screen.top; y < screen.bottom; y += size.bmHeight)
		{
			for (int x = screen.left; x < screen.right; x += size.bmWidth)
				BitBlt(dc, x, y, size.bmWidth, size.bmHeight, memory, 0, 0, SRCCOPY);
		}
	}
	else
	{
		const int across = screen.right - screen.left;
		const int down = screen.bottom - screen.top;
		int width = size.bmWidth; // 0, centred
		int height = size.bmHeight;
		if (m_style == 2) // stretched
		{
			width = across;
			height = down;
		}
		else if (m_style == 6 || m_style == 10 || m_style == 22) // fit, fill, span
		{
			const int byWidth = MulDiv(size.bmHeight, across, size.bmWidth);
			const bool useWidth = m_style == 6 ? byWidth <= down : byWidth >= down;
			width = useWidth ? across : MulDiv(size.bmWidth, down, size.bmHeight);
			height = useWidth ? byWidth : down;
		}
		SetStretchBltMode(dc, HALFTONE);
		SetBrushOrgEx(dc, 0, 0, nullptr);
		StretchBlt(dc, screen.left + (across - width) / 2, screen.top + (down - height) / 2, width, height,
			memory, 0, 0, size.bmWidth, size.bmHeight, SRCCOPY);
	}

	SelectObject(memory, old);
	DeleteDC(memory);
}
