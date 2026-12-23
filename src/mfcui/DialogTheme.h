#pragma once

#include <windows.h>
#include <dwmapi.h>

namespace DialogTheme
{
// Dark title bar matching the main window's black caption, plus Win11
// rounded corners. Best effort: older Windows simply keeps its defaults.
inline void applyModernChrome(HWND hwnd)
{
    if (!hwnd)
        return;

    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    constexpr DWORD kDwmwaUseImmersiveDarkModeLegacy = 19;  // pre-20H1
    constexpr DWORD kDwmwaWindowCornerPreference = 33;
    constexpr DWORD kDwmwcpRound = 2;

    const BOOL dark = TRUE;
    if (FAILED(::DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode,
                                       &dark, sizeof(dark)))) {
        ::DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkModeLegacy,
                                &dark, sizeof(dark));
    }
    ::DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference,
                            &kDwmwcpRound, sizeof(kDwmwcpRound));
}
}
