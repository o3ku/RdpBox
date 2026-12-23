#pragma once

#include <cstdint>
#include <string>

namespace ui
{
enum class MainWindowTabStatus
{
    Inactive,
    ConnectedGood,
    ConnectedWarn,
    ConnectedBad,
};

struct MainWindowConnectionInfo
{
    std::string codecName;
    std::uint32_t rtt = 0;
    bool rttAvailable = false;
};

struct TabContextMenuState
{
    bool fullScreenEnabled = false;
    bool editEnabled = false;
    bool duplicateEnabled = false;
    bool copyAddressEnabled = false;
    bool openConsoleEnabled = false;
    bool reconnectEnabled = false;
    bool closeEnabled = false;
    std::wstring fullScreenText;
    std::wstring copyAddressText;
};

enum class TabContextCommand
{
    None,
    ToggleFullScreen,
    Edit,
    Duplicate,
    CopyAddress,
    OpenConsole,
    Reconnect,
    Close,
};

MainWindowTabStatus tabStatusForConnection(bool connected,
                                           const MainWindowConnectionInfo &connectionInfo);

std::wstring tabTooltipText(const MainWindowConnectionInfo &connectionInfo);

// hasProfile: the session's profile still exists in the repository (it may
// have been deleted while the tab stayed open); Edit/Duplicate/Copy need it.
TabContextMenuState tabContextMenuState(int tabIndex,
                                        int selectedIndex,
                                        bool hasTab,
                                        bool fullScreen,
                                        bool hasProfile = true);

TabContextCommand tabContextCommandForMenuId(unsigned int commandId, bool hasTab);

// Tab title for a session: console sessions carry a " (console)" suffix so
// they cannot be confused with the profile's regular tab. The suffix is a
// property of the session, so it survives profile renames/Edit sync.
std::wstring sessionTabTitle(const std::wstring &profileName, bool consoleSession);
}
