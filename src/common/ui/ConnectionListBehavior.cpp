#include "common/ui/ConnectionListBehavior.h"

#include <algorithm>
#include <cwctype>

ConnectionSessionPhase connectionListPhaseForProfile(
    const std::wstring &profileName,
    const std::vector<ConnectionSessionState> &sessionStates)
{
    ConnectionSessionPhase phase = ConnectionSessionPhase::Disconnected;
    for (const ConnectionSessionState &state : sessionStates) {
        if (!profileNamesEqual(state.profileName, profileName))
            continue;
        if (state.phase == ConnectionSessionPhase::Connected)
            return state.phase;
        if (state.phase == ConnectionSessionPhase::Connecting)
            phase = state.phase;
    }
    return phase;
}

std::vector<std::wstring> connectedProfileNamesForStates(
    const std::vector<ConnectionSessionState> &sessionStates)
{
    std::vector<std::wstring> names;
    for (const ConnectionSessionState &state : sessionStates) {
        if (state.phase == ConnectionSessionPhase::Connected)
            names.push_back(state.profileName);
    }
    return names;
}

std::wstring connectionListStatusText(
    const std::wstring &profileName,
    const std::vector<ConnectionSessionState> &sessionStates)
{
    for (const ConnectionSessionState &state : sessionStates) {
        if (state.profileName != profileName)
            continue;
        switch (state.phase) {
        case ConnectionSessionPhase::Connected: return L"Connected";
        case ConnectionSessionPhase::Connecting: return L"Connecting...";
        case ConnectionSessionPhase::Disconnected: return L"Disconnected";
        }
    }
    return L"";
}

bool isProfileConnected(const std::wstring &profileName,
                        const std::vector<std::wstring> &connectedProfileNames)
{
    return std::find(connectedProfileNames.begin(), connectedProfileNames.end(), profileName)
        != connectedProfileNames.end();
}

ConnectionListButtonState connectionListButtonState(
    const std::vector<Profile> &visibleProfiles,
    const std::vector<int> &selectedIndices,
    const std::vector<std::wstring> &connectedProfileNames)
{
    ConnectionListButtonState state;
    const int selectedCount = static_cast<int>(selectedIndices.size());
    state.editEnabled = selectedCount == 1;
    state.deleteEnabled = selectedCount > 0;
    state.duplicateEnabled = selectedCount > 0;

    if (selectedCount <= 0)
        return state;

    bool allConnected = true;
    for (int index : selectedIndices) {
        if (index < 0 || index >= static_cast<int>(visibleProfiles.size()))
            continue;

        if (!isProfileConnected(visibleProfiles[static_cast<std::size_t>(index)].name,
                                connectedProfileNames)) {
            allConnected = false;
            break;
        }
    }

    state.connectEnabled = !allConnected;
    return state;
}

std::vector<std::wstring> connectableProfileNamesForSelection(
    const std::vector<Profile> &visibleProfiles,
    const std::vector<int> &selectedIndices,
    const std::vector<std::wstring> &connectedProfileNames)
{
    std::vector<std::wstring> names;
    for (int index : selectedIndices) {
        if (index < 0 || index >= static_cast<int>(visibleProfiles.size()))
            continue;

        const std::wstring &profileName = visibleProfiles[static_cast<std::size_t>(index)].name;
        if (!isProfileConnected(profileName, connectedProfileNames))
            names.push_back(profileName);
    }
    return names;
}

bool shouldActivateConnectionListSelection(bool hasKeyboardModifiers, bool isEnterKey)
{
    return isEnterKey && !hasKeyboardModifiers;
}

bool shouldToggleSelectionOnSpace(bool hasKeyboardModifiers,
                                  bool isSpaceKey,
                                  bool isAutoRepeat)
{
    return isSpaceKey && !hasKeyboardModifiers && !isAutoRepeat;
}

std::optional<int> reorderDeltaForConnectionList(bool controlDown,
                                                  bool altDown,
                                                  bool shiftDown,
                                                  bool upKey,
                                                  bool downKey)
{
    if (!controlDown || !altDown || shiftDown)
        return std::nullopt;
    if (upKey == downKey)
        return std::nullopt;

    return upKey ? -1 : 1;
}

ConnectionListKeyAction connectionListKeyAction(ConnectionListKey key,
                                                bool controlDown,
                                                bool altDown,
                                                bool shiftDown,
                                                bool searchFocused)
{
    switch (key) {
    case ConnectionListKey::Up:
    case ConnectionListKey::Down:
        if (controlDown && altDown && !shiftDown)
            return searchFocused ? ConnectionListKeyAction::None
                                 : ConnectionListKeyAction::ReorderProfile;
        if (altDown)
            return ConnectionListKeyAction::None;
        if (shiftDown)
            return ConnectionListKeyAction::ExtendSelection;
        if (controlDown)
            return ConnectionListKeyAction::MoveCurrentOnly;
        return ConnectionListKeyAction::SingleSelectMove;
    case ConnectionListKey::Home:
    case ConnectionListKey::End:
        // Caret movement in the search box; the list keeps these.
        if (altDown || searchFocused)
            return ConnectionListKeyAction::None;
        return shiftDown ? ConnectionListKeyAction::ExtendSelection
                         : ConnectionListKeyAction::SingleSelectMove;
    case ConnectionListKey::PageUp:
    case ConnectionListKey::PageDown:
        if (altDown || controlDown)
            return ConnectionListKeyAction::None;
        return shiftDown ? ConnectionListKeyAction::ExtendSelection
                         : ConnectionListKeyAction::SingleSelectMove;
    case ConnectionListKey::SelectAll:
        // Ctrl+A selects the search text while typing.
        if (!controlDown || altDown || shiftDown || searchFocused)
            return ConnectionListKeyAction::None;
        return ConnectionListKeyAction::SelectAllVisible;
    case ConnectionListKey::Other:
        return ConnectionListKeyAction::None;
    }
    return ConnectionListKeyAction::None;
}

int clampedConnectionListRow(int currentRow, int itemCount, int delta)
{
    if (itemCount <= 0)
        return -1;
    if (currentRow < 0 || currentRow >= itemCount)
        return delta < 0 ? itemCount - 1 : 0;

    return std::clamp(currentRow + delta, 0, itemCount - 1);
}

std::vector<int> connectionListRangeRows(int anchorRow, int targetRow, int itemCount)
{
    std::vector<int> rows;
    if (itemCount <= 0)
        return rows;

    const int first = std::clamp(std::min(anchorRow, targetRow), 0, itemCount - 1);
    const int last = std::clamp(std::max(anchorRow, targetRow), 0, itemCount - 1);
    for (int row = first; row <= last; ++row)
        rows.push_back(row);
    return rows;
}

std::optional<ConnectionListShiftSelectionResult> extendConnectionListSelection(
    const ConnectionListShiftSelection &state,
    int currentRow,
    int itemCount,
    int targetRow)
{
    if (itemCount <= 0 || currentRow < 0 || currentRow >= itemCount)
        return std::nullopt;

    const bool continuing = state.anchorRow >= 0 && state.anchorRow < itemCount
        && state.targetRow == currentRow;
    const int anchorRow = continuing ? state.anchorRow : currentRow;
    const int clampedTarget = std::clamp(targetRow, 0, itemCount - 1);

    ConnectionListShiftSelectionResult result;
    result.targetRow = clampedTarget;
    result.selectedRows = connectionListRangeRows(anchorRow, clampedTarget, itemCount);
    result.state = {anchorRow, clampedTarget};
    return result;
}

std::vector<int> retainedSelectionRowsForProfiles(
    const std::vector<Profile> &visibleProfiles,
    const std::vector<std::wstring> &preferredProfileNames,
    bool allowFallbackSelection)
{
    std::vector<int> rows;
    for (int index = 0; index < static_cast<int>(visibleProfiles.size()); ++index) {
        const std::wstring &name = visibleProfiles[static_cast<std::size_t>(index)].name;
        if (std::find(preferredProfileNames.begin(), preferredProfileNames.end(), name)
            != preferredProfileNames.end()) {
            rows.push_back(index);
        }
    }

    if (allowFallbackSelection && rows.empty() && !visibleProfiles.empty())
        rows.push_back(0);

    return rows;
}

std::wstring duplicateProfileName(const std::wstring &profileName,
                                 const std::vector<std::wstring> &existingNames)
{
    const std::wstring baseName = profileName.empty() ? L"unnamed" : profileName;

    std::size_t digitCount = 0;
    while (digitCount < baseName.size()
           && std::iswdigit(static_cast<wint_t>(baseName[baseName.size() - 1 - digitCount])))
        ++digitCount;
    if (digitCount > 9) // ponytail: >9 digits is not a counter, treat the name as unnumbered
        digitCount = 0;

    std::wstring base = baseName;
    unsigned long number = 1;
    if (digitCount > 0) {
        base.resize(baseName.size() - digitCount);
        number = std::wcstoul(baseName.c_str() + baseName.size() - digitCount, nullptr, 10) + 1;
    }

    std::wstring candidate = base + std::to_wstring(number);
    // Name uniqueness is case-insensitive, so the candidate check must be
    // too: with ALPHA1 taken, duplicating alpha must skip to alpha2.
    const auto taken = [&existingNames](const std::wstring &name) {
        return std::any_of(existingNames.begin(), existingNames.end(),
                           [&name](const std::wstring &existing) {
                               return profileNamesEqual(existing, name);
                           });
    };
    while (taken(candidate))
        candidate = base + std::to_wstring(++number);
    return candidate;
}

Profile duplicateProfileDraft(const Profile &profile,
                              const std::vector<std::wstring> &existingNames)
{
    Profile duplicate = profile;
    duplicate.name = duplicateProfileName(profile.name, existingNames);
    return duplicate;
}

std::size_t repositoryTargetIndexForVisibleInsertIndex(
    const std::vector<Profile> &repositoryProfiles,
    const std::vector<Profile> &visibleProfiles,
    int insertIndex)
{
    if (visibleProfiles.empty())
        return 0;

    auto findFullIndex = [&](const std::wstring &name) {
        for (std::size_t index = 0; index < repositoryProfiles.size(); ++index) {
            if (repositoryProfiles[index].name == name)
                return index;
        }
        return repositoryProfiles.size();
    };

    if (insertIndex <= 0)
        return findFullIndex(visibleProfiles.front().name);

    if (insertIndex >= static_cast<int>(visibleProfiles.size())) {
        const std::size_t lastIndex = findFullIndex(visibleProfiles.back().name);
        return lastIndex >= repositoryProfiles.size() ? repositoryProfiles.size() : lastIndex + 1;
    }

    return findFullIndex(visibleProfiles[static_cast<std::size_t>(insertIndex)].name);
}

std::optional<int> targetSelectionIndex(int currentIndex, int itemCount, int delta)
{
    if (delta == 0 || itemCount <= 0)
        return std::nullopt;
    if (currentIndex < 0 || currentIndex >= itemCount)
        return std::nullopt;

    const int targetIndex = currentIndex + delta;
    if (targetIndex < 0 || targetIndex >= itemCount)
        return std::nullopt;

    return targetIndex;
}

namespace
{
// Case-insensitive ordering with the same C-locale towlower folding as
// profile-name identity, so sort order matches name matching.
int compareInsensitive(const std::wstring &left, const std::wstring &right)
{
    const std::size_t common = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < common; ++i) {
        const auto a = static_cast<wint_t>(std::towlower(left[i]));
        const auto b = static_cast<wint_t>(std::towlower(right[i]));
        if (a != b)
            return a < b ? -1 : 1;
    }
    if (left.size() == right.size())
        return 0;
    return left.size() < right.size() ? -1 : 1;
}

int compareByColumn(const Profile &left, const Profile &right,
                    ConnectionListColumn column)
{
    switch (column) {
    case ConnectionListColumn::Name:
        return compareInsensitive(left.name, right.name);
    case ConnectionListColumn::User:
        return compareInsensitive(left.username, right.username);
    case ConnectionListColumn::Description:
        return compareInsensitive(left.description, right.description);
    case ConnectionListColumn::Address: {
        const std::vector<ProfileAddress> a = profileAddresses(left);
        const std::vector<ProfileAddress> b = profileAddresses(right);
        if (a.empty() || b.empty()) {
            if (a.empty() && b.empty())
                return 0;
            return a.empty() ? 1 : -1; // no enabled address: last
        }
        const int byHost = compareInsensitive(a.front().host, b.front().host);
        if (byHost != 0)
            return byHost;
        if (a.front().port == b.front().port)
            return 0;
        return a.front().port < b.front().port ? -1 : 1;
    }
    }
    return 0;
}
}

void sortConnectionListProfiles(std::vector<Profile> &profiles,
                                ConnectionListColumn column,
                                bool ascending)
{
    std::stable_sort(profiles.begin(), profiles.end(),
                     [column, ascending](const Profile &left, const Profile &right) {
        const int byColumn = compareByColumn(left, right, column);
        if (byColumn != 0) {
            // The no-address-last rule holds in both directions.
            if (column == ConnectionListColumn::Address
                && (profileAddresses(left).empty() != profileAddresses(right).empty()))
                return byColumn < 0;
            return ascending ? byColumn < 0 : byColumn > 0;
        }
        return compareInsensitive(left.name, right.name) < 0;
    });
}
