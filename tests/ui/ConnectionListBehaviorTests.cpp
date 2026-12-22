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
        assert(keyboardMoveDeltaForConnectionList(true, false, false, true, false).value() == -1);
        assert(keyboardMoveDeltaForConnectionList(true, false, false, false, true).value() == 1);
        assert(!keyboardMoveDeltaForConnectionList(false, false, false, true, false).has_value());
        assert(!keyboardMoveDeltaForConnectionList(true, true, false, true, false).has_value());
        assert(!keyboardMoveDeltaForConnectionList(true, false, true, true, false).has_value());
        assert(!keyboardMoveDeltaForConnectionList(true, false, false, false, false).has_value());
        assert(!keyboardMoveDeltaForConnectionList(true, false, false, true, true).has_value());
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

    return 0;
}
