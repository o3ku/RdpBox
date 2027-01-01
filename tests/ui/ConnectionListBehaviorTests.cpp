#include <cassert>
#include <utility>

#include "common/ui/ConnectionListBehavior.h"

namespace
{
Profile profile(std::wstring name, std::wstring host = L"host")
{
    Profile result;
    result.name = std::move(name);
    result.host = std::move(host);
    result.port = 3389;
    return result;
}
}

int main()
{
    const std::vector<Profile> visibleProfiles = {
        profile(L"alpha"),
        profile(L"beta"),
        profile(L"gamma"),
    };
    const std::vector<std::wstring> connectedNames = {L"beta"};

    assert(isProfileConnected(L"beta", connectedNames));
    assert(!isProfileConnected(L"Beta", connectedNames));
    assert(!isProfileConnected(L"gamma", connectedNames));

    {
        const std::vector<ConnectionSessionState> states = {
            {L"alpha", ConnectionSessionPhase::Connecting},
            {L"beta", ConnectionSessionPhase::Connected},
            {L"gamma", ConnectionSessionPhase::Disconnected},
        };
        assert(connectionListStatusText(L"alpha", states) == L"Connecting...");
        assert(connectionListStatusText(L"beta", states) == L"Connected");
        assert(connectionListStatusText(L"gamma", states) == L"Disconnected");
        assert(connectionListStatusText(L"delta", states).empty());
        const std::vector<std::wstring> derived = connectedProfileNamesForStates(states);
        assert(derived.size() == 1);
        assert(derived[0] == L"beta");
    }

    {
        using Phase = ConnectionSessionPhase;
        std::vector<ConnectionSessionState> tabs = {
            {L"other", Phase::Connected},
            {L"Alpha", Phase::Connecting},
            {L"alpha", Phase::Connected},
        };
        assert(connectionListPhaseForProfile(L"alpha", tabs) == Phase::Connected);
        std::swap(tabs[1], tabs[2]);
        assert(connectionListPhaseForProfile(L"alpha", tabs) == Phase::Connected);
        tabs[1].phase = Phase::Disconnected;
        assert(connectionListPhaseForProfile(L"alpha", tabs) == Phase::Connecting);
        tabs.pop_back();
        assert(connectionListPhaseForProfile(L"alpha", tabs) == Phase::Disconnected);
        tabs.pop_back();
        assert(connectionListPhaseForProfile(L"alpha", tabs) == Phase::Disconnected);
    }

    {
        const ConnectionListButtonState state =
            connectionListButtonState(visibleProfiles, {}, connectedNames);
        assert(!state.editEnabled);
        assert(!state.deleteEnabled);
        assert(!state.duplicateEnabled);
        assert(!state.connectEnabled);
    }

    {
        const ConnectionListButtonState state =
            connectionListButtonState(visibleProfiles, {0}, connectedNames);
        assert(state.editEnabled);
        assert(state.deleteEnabled);
        assert(state.duplicateEnabled);
        assert(state.connectEnabled);
    }

    {
        const ConnectionListButtonState state =
            connectionListButtonState(visibleProfiles, {1}, connectedNames);
        assert(state.editEnabled);
        assert(state.deleteEnabled);
        assert(state.duplicateEnabled);
        assert(!state.connectEnabled);
    }

    {
        const ConnectionListButtonState state =
            connectionListButtonState(visibleProfiles, {0, 1}, connectedNames);
        assert(!state.editEnabled);
        assert(state.deleteEnabled);
        assert(state.duplicateEnabled);
        assert(state.connectEnabled);
    }

    {
        const auto names =
            connectableProfileNamesForSelection(visibleProfiles, {0, 1, 2, 99}, connectedNames);
        assert(names.size() == 2);
        assert(names[0] == L"alpha");
        assert(names[1] == L"gamma");
    }

    {
        assert(shouldActivateConnectionListSelection(false, true));
        assert(!shouldActivateConnectionListSelection(true, true));
        assert(!shouldActivateConnectionListSelection(false, false));
    }

    {
        assert(shouldToggleSelectionOnSpace(false, true, false));
        assert(!shouldToggleSelectionOnSpace(true, true, false));
        assert(!shouldToggleSelectionOnSpace(false, false, false));
        assert(!shouldToggleSelectionOnSpace(false, true, true));
    }

    {
        // Reorder moved to Ctrl+Alt+Up/Down; Ctrl+Up/Down moves only the
        // current row now.
        assert(reorderDeltaForConnectionList(true, true, false, true, false).value() == -1);
        assert(reorderDeltaForConnectionList(true, true, false, false, true).value() == 1);
        assert(!reorderDeltaForConnectionList(true, false, false, true, false).has_value());
        assert(!reorderDeltaForConnectionList(false, true, false, true, false).has_value());
        assert(!reorderDeltaForConnectionList(true, true, true, true, false).has_value());
        assert(!reorderDeltaForConnectionList(true, true, false, false, false).has_value());
        assert(!reorderDeltaForConnectionList(true, true, false, true, true).has_value());
    }

    {
        using Key = ConnectionListKey;
        using Action = ConnectionListKeyAction;
        const auto action = [](Key key, bool ctrl, bool alt, bool shift, bool search) {
            return connectionListKeyAction(key, ctrl, alt, shift, search);
        };

        // List focus.
        assert(action(Key::Down, false, false, false, false) == Action::SingleSelectMove);
        assert(action(Key::Down, true, false, false, false) == Action::MoveCurrentOnly);
        assert(action(Key::Up, false, false, true, false) == Action::ExtendSelection);
        assert(action(Key::Down, true, false, true, false) == Action::ExtendSelection);
        assert(action(Key::Down, true, true, false, false) == Action::ReorderProfile);
        assert(action(Key::Down, false, true, false, false) == Action::None);
        assert(action(Key::Home, false, false, false, false) == Action::SingleSelectMove);
        assert(action(Key::End, true, false, false, false) == Action::SingleSelectMove);
        assert(action(Key::End, false, false, true, false) == Action::ExtendSelection);
        assert(action(Key::PageDown, false, false, false, false) == Action::SingleSelectMove);
        assert(action(Key::PageUp, false, false, true, false) == Action::ExtendSelection);
        assert(action(Key::PageDown, true, false, false, false) == Action::None);
        assert(action(Key::SelectAll, true, false, false, false) == Action::SelectAllVisible);
        assert(action(Key::Other, true, false, false, false) == Action::None);

        // Search focus: text-editing keys stay, the rest act on the list.
        assert(action(Key::Down, true, false, false, true) == Action::MoveCurrentOnly);
        assert(action(Key::Down, false, false, true, true) == Action::ExtendSelection);
        assert(action(Key::PageDown, false, false, false, true) == Action::SingleSelectMove);
        assert(action(Key::SelectAll, true, false, false, true) == Action::None);
        assert(action(Key::Home, false, false, false, true) == Action::None);
        assert(action(Key::End, true, false, false, true) == Action::None);
        assert(action(Key::Down, true, true, false, true) == Action::None);
    }

    {
        assert(clampedConnectionListRow(2, 5, 1) == 3);
        assert(clampedConnectionListRow(4, 5, 1) == 4);
        assert(clampedConnectionListRow(0, 5, -1) == 0);
        assert(clampedConnectionListRow(3, 5, 10) == 4);
        assert(clampedConnectionListRow(1, 5, -10) == 0);
        assert(clampedConnectionListRow(-1, 5, 1) == 0);
        assert(clampedConnectionListRow(-1, 5, -1) == 4);
        assert(clampedConnectionListRow(0, 0, 1) == -1);

        assert((connectionListRangeRows(2, 4, 6) == std::vector<int>{2, 3, 4}));
        assert((connectionListRangeRows(4, 2, 6) == std::vector<int>{2, 3, 4}));
        assert((connectionListRangeRows(0, 99, 3) == std::vector<int>{0, 1, 2}));
        assert(connectionListRangeRows(0, 1, 0).empty());
    }

    {
        // Shift+Down three times from row 1, then Shift+Up once: the
        // anchor stays at 1 and the range shrinks back to 1..3.
        ConnectionListShiftSelection state;
        auto step = extendConnectionListSelection(state, 1, 10, 2);
        assert(step && step->targetRow == 2);
        assert((step->selectedRows == std::vector<int>{1, 2}));
        state = step->state;
        step = extendConnectionListSelection(state, 2, 10, 3);
        assert(step && (step->selectedRows == std::vector<int>{1, 2, 3}));
        state = step->state;
        step = extendConnectionListSelection(state, 3, 10, 4);
        assert(step && (step->selectedRows == std::vector<int>{1, 2, 3, 4}));
        state = step->state;
        step = extendConnectionListSelection(state, 4, 10, 3);
        assert(step && step->targetRow == 3);
        assert((step->selectedRows == std::vector<int>{1, 2, 3}));
        state = step->state;

        // Crossing the anchor flips the range to the other side.
        step = extendConnectionListSelection(state, 3, 10, 0);
        assert(step && (step->selectedRows == std::vector<int>{0, 1}));
        state = step->state;

        // A current row that is not the previous target (click, plain
        // move, filter change) starts a fresh anchor there.
        step = extendConnectionListSelection(state, 7, 10, 8);
        assert(step && (step->selectedRows == std::vector<int>{7, 8}));
        assert(step->state.anchorRow == 7);

        assert(!extendConnectionListSelection(state, -1, 10, 0).has_value());
        assert(!extendConnectionListSelection(state, 0, 0, 0).has_value());
    }

    {
        const auto rows = retainedSelectionRowsForProfiles(visibleProfiles, {L"gamma", L"alpha"});
        assert(rows.size() == 2);
        assert(rows[0] == 0);
        assert(rows[1] == 2);

        const auto fallbackRows = retainedSelectionRowsForProfiles(visibleProfiles, {L"missing"});
        assert(fallbackRows.size() == 1);
        assert(fallbackRows[0] == 0);

        assert(retainedSelectionRowsForProfiles({}, {L"alpha"}).empty());
    }

    {
        Profile named = profile(L"alpha");
        assert(duplicateProfileDraft(named).name == L"alpha1");
        assert(duplicateProfileDraft(profile(L"alpha7")).name == L"alpha8");
        assert(duplicateProfileDraft(profile(L"alpha 3")).name == L"alpha 4");
        assert(duplicateProfileDraft(profile(L"123")).name == L"124");
        assert(duplicateProfileDraft(profile(L"alpha9999999999")).name == L"alpha99999999991");
        named.name.clear();
        assert(duplicateProfileDraft(named).name == L"unnamed1");

        assert(duplicateProfileName(L"alpha", {L"alpha1", L"alpha2"}) == L"alpha3");
        assert(duplicateProfileName(L"alpha1", {L"alpha2"}) == L"alpha3");
        assert(duplicateProfileName(L"dev7", {L"dev8"}) == L"dev9");
        // Uniqueness is case-insensitive: ALPHA1 taken means alpha -> alpha2.
        assert(duplicateProfileName(L"alpha", {L"ALPHA1"}) == L"alpha2");
    }

    {
        const std::vector<Profile> repositoryProfiles = {
            profile(L"alpha"),
            profile(L"beta"),
            profile(L"gamma"),
            profile(L"delta"),
            profile(L"epsilon"),
        };
        const std::vector<Profile> filteredProfiles = {
            profile(L"beta"),
            profile(L"delta"),
        };

        assert(repositoryTargetIndexForVisibleInsertIndex(repositoryProfiles, filteredProfiles, -1) == 1);
        assert(repositoryTargetIndexForVisibleInsertIndex(repositoryProfiles, filteredProfiles, 0) == 1);
        assert(repositoryTargetIndexForVisibleInsertIndex(repositoryProfiles, filteredProfiles, 1) == 3);
        assert(repositoryTargetIndexForVisibleInsertIndex(repositoryProfiles, filteredProfiles, 2) == 4);
        assert(repositoryTargetIndexForVisibleInsertIndex(repositoryProfiles, filteredProfiles, 99) == 4);
        assert(repositoryTargetIndexForVisibleInsertIndex(repositoryProfiles, {}, 0) == 0);
    }

    {
        assert(targetSelectionIndex(1, 3, 1).value() == 2);
        assert(targetSelectionIndex(1, 3, -1).value() == 0);
        assert(!targetSelectionIndex(0, 3, -1).has_value());
        assert(!targetSelectionIndex(2, 3, 1).has_value());
        assert(!targetSelectionIndex(-1, 3, 1).has_value());
        assert(!targetSelectionIndex(1, 3, 0).has_value());
    }

    // Header sort: case-insensitive, Address by first enabled address
    // (disabled first line skipped, port breaks host ties, no enabled
    // address last in both directions), Description plain text.
    {
        Profile b = profile(L"bravo", L"#10.0.0.1");
        b.extraAddresses = {L"10.0.0.2"};
        b.description = L"zeta";
        Profile a = profile(L"Alpha", L"10.0.0.2");
        a.port = 3390;
        a.description = L"Beta note";
        Profile c = profile(L"charlie", L"#10.0.0.3");
        c.description = L"alpha note";
        std::vector<Profile> rows = {b, a, c};

        sortConnectionListProfiles(rows, ConnectionListColumn::Name, true);
        assert(rows[0].name == L"Alpha" && rows[2].name == L"charlie");
        sortConnectionListProfiles(rows, ConnectionListColumn::Name, false);
        assert(rows[0].name == L"charlie" && rows[2].name == L"Alpha");

        // bravo's first enabled is 10.0.0.2:3389, Alpha's 10.0.0.2:3390.
        sortConnectionListProfiles(rows, ConnectionListColumn::Address, true);
        assert(rows[0].name == L"bravo" && rows[1].name == L"Alpha"
               && rows[2].name == L"charlie");
        sortConnectionListProfiles(rows, ConnectionListColumn::Address, false);
        assert(rows[0].name == L"Alpha" && rows[1].name == L"bravo"
               && rows[2].name == L"charlie");

        sortConnectionListProfiles(rows, ConnectionListColumn::Description, true);
        assert(rows[0].name == L"charlie" && rows[1].name == L"Alpha"
               && rows[2].name == L"bravo");
    }

    return 0;
}
