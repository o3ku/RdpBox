#include <cassert>

#include "resources/resource.h"
#include "common/ui/MainWindowTabBehavior.h"

int main()
{
    using ui::MainWindowConnectionInfo;
    using ui::MainWindowTabStatus;
    using ui::TabContextCommand;

    assert(ui::tabStatusForConnection(false, MainWindowConnectionInfo{"GFX", 10, true})
           == MainWindowTabStatus::Inactive);
    assert(ui::tabStatusForConnection(true, MainWindowConnectionInfo{"GFX", 0, false})
           == MainWindowTabStatus::ConnectedGood);
    assert(ui::tabStatusForConnection(true, MainWindowConnectionInfo{"GFX", 100, true})
           == MainWindowTabStatus::ConnectedGood);
    assert(ui::tabStatusForConnection(true, MainWindowConnectionInfo{"GFX", 101, true})
           == MainWindowTabStatus::ConnectedWarn);
    assert(ui::tabStatusForConnection(true, MainWindowConnectionInfo{"GFX", 300, true})
           == MainWindowTabStatus::ConnectedWarn);
    assert(ui::tabStatusForConnection(true, MainWindowConnectionInfo{"GFX", 301, true})
           == MainWindowTabStatus::ConnectedBad);

    assert(ui::tabTooltipText(MainWindowConnectionInfo{"", 42, true}).empty());
    assert(ui::tabTooltipText(MainWindowConnectionInfo{"GFX", 0, false}) == L"Codec: GFX");
    assert(ui::tabTooltipText(MainWindowConnectionInfo{"NSCodec", 42, true})
           == L"Codec: NSCodec, Delay: 42 ms");

    {
        const auto state = ui::tabContextMenuState(1, 1, true, false);
        assert(state.fullScreenEnabled);
        assert(state.reconnectEnabled);
        assert(state.closeEnabled);
        assert(state.fullScreenText == L"Full Screen");
        assert(state.editEnabled);
        assert(state.duplicateEnabled);
        assert(state.copyAddressEnabled);
        assert(state.openConsoleEnabled);
        assert(state.copyAddressText == L"Copy Address");
    }

    {
        // Profile deleted while the tab stayed open: Edit/Duplicate/Copy
        // disable, Reconnect/Close keep working on the session snapshot.
        const auto state = ui::tabContextMenuState(0, 0, true, false, false);
        assert(!state.editEnabled);
        assert(!state.duplicateEnabled);
        assert(!state.copyAddressEnabled);
        assert(!state.openConsoleEnabled);
        assert(state.reconnectEnabled);
        assert(state.closeEnabled);
    }

    {
        const auto state = ui::tabContextMenuState(0, 0, true, false, true);
        assert(state.copyAddressText == L"Copy Address");
    }

    {
        const auto state = ui::tabContextMenuState(0, 1, true, true);
        assert(!state.fullScreenEnabled);
        assert(state.reconnectEnabled);
        assert(state.closeEnabled);
        assert(state.fullScreenText == L"Exit Full Screen");
    }

    {
        const auto state = ui::tabContextMenuState(1, 1, false, false);
        assert(state.fullScreenEnabled);
        assert(!state.reconnectEnabled);
        assert(!state.closeEnabled);
    }

    assert(ui::tabContextCommandForMenuId(ID_TAB_FULLSCREEN, true)
           == TabContextCommand::ToggleFullScreen);
    assert(ui::tabContextCommandForMenuId(ID_TAB_EDIT, true)
           == TabContextCommand::Edit);
    assert(ui::tabContextCommandForMenuId(ID_TAB_DUPLICATE, true)
           == TabContextCommand::Duplicate);
    assert(ui::tabContextCommandForMenuId(ID_TAB_COPY_ADDRESS, true)
           == TabContextCommand::CopyAddress);
    assert(ui::tabContextCommandForMenuId(ID_TAB_OPEN_CONSOLE, true)
           == TabContextCommand::OpenConsole);
    assert(ui::tabContextCommandForMenuId(ID_TAB_OPEN_CONSOLE, false)
           == TabContextCommand::None);
    assert(ui::tabContextCommandForMenuId(ID_TAB_RECONNECT, true)
           == TabContextCommand::Reconnect);
    assert(ui::tabContextCommandForMenuId(ID_TAB_CLOSE, true)
           == TabContextCommand::Close);
    assert(ui::tabContextCommandForMenuId(ID_TAB_FULLSCREEN, false)
           == TabContextCommand::None);
    assert(ui::tabContextCommandForMenuId(0, true) == TabContextCommand::None);

    // Console tab titles carry the suffix; regular ones do not, and the
    // suffix follows the session across a profile rename.
    assert(ui::sessionTabTitle(L"alpha", false) == L"alpha");
    assert(ui::sessionTabTitle(L"alpha", true) == L"alpha (console)");
    assert(ui::sessionTabTitle(L"beta", true) == L"beta (console)");
    assert(ui::sessionTabTitle(L"", false) == L"(unnamed)");
    assert(ui::sessionTabTitle(L"", true) == L"(unnamed) (console)");

    return 0;
}
