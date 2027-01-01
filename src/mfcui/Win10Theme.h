#pragma once

#include <windows.h>

namespace Win10Theme
{
constexpr COLORREF kBrandAccent = RGB(203, 131, 6);
constexpr COLORREF kBrandAccentDark = RGB(112, 70, 0);
// Dialog accent family derived from kBrandAccent: Strong is darkened so
// white text on it stays readable (contrast ~4.6:1 vs 3.1:1 for the raw
// brand orange); Light/Pressed are selection/hover fills under dark text.
constexpr COLORREF kBrandAccentStrong = RGB(166, 104, 0);
// Default-button fill is the raw brand orange with near-black text
// (contrast ~6.8:1); white text forced a darkened, brownish orange
// that clashed with the brighter selection border.
constexpr COLORREF kBrandAccentHover = RGB(186, 120, 5);
constexpr COLORREF kBrandAccentLight = RGB(247, 236, 212);
constexpr COLORREF kBrandAccentPressed = RGB(240, 220, 182);
constexpr COLORREF kSurface = RGB(255, 255, 255);
constexpr COLORREF kSurfaceMuted = RGB(243, 243, 243);
constexpr COLORREF kBorder = RGB(204, 204, 204);
// Outer border of input controls (edits, list) on the white dialog:
// kBorder (#cccccc) all but vanished on white and only showed once a
// hover repaint drew it; #a6a6a6 stays flat but is plainly visible.
constexpr COLORREF kControlBorder = RGB(166, 166, 166);
constexpr COLORREF kBorderSubtle = RGB(229, 229, 229);
constexpr COLORREF kText = RGB(33, 33, 33);
constexpr COLORREF kBrandAccentText = RGB(244, 234, 204);
constexpr COLORREF kTextSubtle = RGB(96, 96, 96);
constexpr COLORREF kTextDisabled = RGB(160, 160, 160);
constexpr COLORREF kCloseHover = RGB(232, 17, 35);
constexpr COLORREF kCloseHoverText = RGB(255, 255, 255);
constexpr COLORREF kDanger = RGB(179, 38, 30);
constexpr COLORREF kDangerLight = RGB(253, 236, 234);
constexpr COLORREF kStatusConnected = RGB(46, 158, 79);
constexpr COLORREF kStatusConnecting = RGB(232, 163, 61);
constexpr COLORREF kStatusDisconnected = RGB(160, 160, 160);

// Dark titlebar palette
constexpr COLORREF kCaptionBg = RGB(0, 0, 0);
constexpr COLORREF kCaptionTabActive = RGB(60, 60, 60);
constexpr COLORREF kCaptionTabHover = RGB(55, 55, 55);
constexpr COLORREF kCaptionText = RGB(230, 230, 230);
constexpr COLORREF kCaptionTextSubtle = RGB(170, 170, 170);
constexpr COLORREF kCaptionButtonHover = RGB(64, 64, 64);
constexpr COLORREF kCaptionSeparator = RGB(70, 70, 70);
constexpr COLORREF kCaptionTabActive80 = RGB(62, 48, 11);

inline UINT dpiForWindow(HWND hwnd)
{
    const UINT dpi = hwnd ? ::GetDpiForWindow(hwnd) : 0;
    return dpi ? dpi : 96;
}

// Scale a 96-dpi design value to the window's DPI.
inline int scale(int value, UINT dpi)
{
    return ::MulDiv(value, static_cast<int>(dpi), 96);
}

inline HFONT createUiFont(int pointSize = 9)
{
    HDC dc = ::GetDC(nullptr);
    const int height = -MulDiv(pointSize, ::GetDeviceCaps(dc, LOGPIXELSY), 72);
    ::ReleaseDC(nullptr, dc);

    LOGFONTW lf = {};
    lf.lfHeight = height;
    lf.lfWeight = FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfOutPrecision = OUT_TT_PRECIS;
    lf.lfClipPrecision = CLIP_DEFAULT_PRECIS;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
    wcscpy_s(lf.lfFaceName, L"Segoe UI");
    return ::CreateFontIndirectW(&lf);
}
}
