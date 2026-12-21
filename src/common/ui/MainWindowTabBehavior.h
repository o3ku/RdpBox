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
    bool reconnectEnabled = false;
    bool closeEnabled = false;
    std::wstring fullScreenText;
    // "Copy Address", or "Copy RustDesk ID" for a tunnel-only profile.
    std::wstring copyAddressText;
};

enum class TabContextCommand
{
    None,
    ToggleFullScreen,
    Edit,
    Duplicate,
    CopyAddress,
    Reconnect,
    Close,
};

MainWindowTabStatus tabStatusForConnection(bool connected,
                                           const MainWindowConnectionInfo &connectionInfo);

std::wstring tabTooltipText(const MainWindowConnectionInfo &connectionInfo);

// hasProfile: the session's profile still exists in the repository (it may
// have been deleted while the tab stayed open); Edit/Duplicate/Copy need it.
// tunnelOnly switches the copy item to the RustDesk ID.
TabContextMenuState tabContextMenuState(int tabIndex,
                                        int selectedIndex,
                                        bool hasTab,
                                        bool fullScreen,
                                        bool hasProfile = true,
                                        bool tunnelOnly = false);

TabContextCommand tabContextCommandForMenuId(unsigned int commandId, bool hasTab);
}
