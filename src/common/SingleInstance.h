#pragma once

// Per-front-end single instance (issue #34 item 7): RdpBox.exe (MFC) and
// RdpBoxQt.exe no longer block each other, and a second launch of the same
// front end forwards its known arguments (launch::LaunchArguments only) to
// the running instance with WM_COPYDATA instead of dropping them.
// Windows-only; include only under _WIN32.

#include "common/ConnectionLaunchArgs.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <cstdint>

namespace single_instance
{
enum class FrontEnd
{
    Mfc,
    Qt,
};

inline const wchar_t *mutexName(FrontEnd frontEnd)
{
    return frontEnd == FrontEnd::Qt ? L"RdpBox_SingleInstance_Qt"
                                    : L"RdpBox_SingleInstance_Mfc";
}

// COPYDATASTRUCT::dwData tag; receivers reject anything else.
inline constexpr std::uintptr_t kCopyDataMagic = 0x52445042; // "RDPB"

// Marks the main window so a second launch can find this front end's window
// (both front ends title theirs "RdpBox"), and allows WM_COPYDATA through
// UIPI when the running instance is elevated and the second launch is not.
// The payload is strictly parsed, so allowing the message is safe.
void markMainWindow(HWND window, FrontEnd frontEnd);

// Finds the marked main window, waiting up to timeoutMs for a just-started
// instance to create it (its mutex exists before its window does).
HWND waitForExistingMainWindow(FrontEnd frontEnd, unsigned int timeoutMs);

void bringToForeground(HWND window);

// Sends the arguments and waits for the receiver to accept them.
bool forwardLaunchArguments(HWND window, const launch::LaunchArguments &arguments);

// Receiver side: validates the tag, size and payload framing.
bool tryParseCopyData(const COPYDATASTRUCT *copyData, launch::LaunchArguments &arguments);
}
