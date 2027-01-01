#pragma once

#include "common/profiles/Profile.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

struct ConnectionListButtonState
{
    bool editEnabled = false;
    bool deleteEnabled = false;
    bool duplicateEnabled = false;
    bool connectEnabled = false;
};

enum class ConnectionSessionPhase
{
    Connecting,
    Connected,
    Disconnected
};

struct ConnectionSessionState
{
    std::wstring profileName;
    ConnectionSessionPhase phase = ConnectionSessionPhase::Disconnected;
};

inline bool operator==(const ConnectionSessionState &left, const ConnectionSessionState &right)
{
    return left.profileName == right.profileName && left.phase == right.phase;
}

// The regular and console tabs share one sidebar row. A live connection
// wins over a pending one; an absent session uses the inactive dot.
ConnectionSessionPhase connectionListPhaseForProfile(
    const std::wstring &profileName,
    const std::vector<ConnectionSessionState> &sessionStates);

std::vector<std::wstring> connectedProfileNamesForStates(
    const std::vector<ConnectionSessionState> &sessionStates);

std::wstring connectionListStatusText(
    const std::wstring &profileName,
    const std::vector<ConnectionSessionState> &sessionStates);

// Kept for button-state logic that only needs the connected subset.
bool isProfileConnected(const std::wstring &profileName,
                        const std::vector<std::wstring> &connectedProfileNames);

ConnectionListButtonState connectionListButtonState(
    const std::vector<Profile> &visibleProfiles,
    const std::vector<int> &selectedIndices,
    const std::vector<std::wstring> &connectedProfileNames);

std::vector<std::wstring> connectableProfileNamesForSelection(
    const std::vector<Profile> &visibleProfiles,
    const std::vector<int> &selectedIndices,
    const std::vector<std::wstring> &connectedProfileNames);

bool shouldActivateConnectionListSelection(bool hasKeyboardModifiers, bool isEnterKey);

// Space toggles the current row's selection in the connection list instead
// of reaching the search box, so search text can no longer contain spaces.
// Modified Space (Ctrl/Alt/Shift/...) keeps its original meaning, and
// auto-repeat from holding the key toggles only once.
bool shouldToggleSelectionOnSpace(bool hasKeyboardModifiers,
                                  bool isSpaceKey,
                                  bool isAutoRepeat);

// Ctrl+Alt+Up/Down reorders the single selected profile. Plain
// Ctrl+Up/Down used to do this in the Qt front end; it now moves only
// the current row (see connectionListKeyAction), matching Explorer.
std::optional<int> reorderDeltaForConnectionList(bool controlDown,
                                                  bool altDown,
                                                  bool shiftDown,
                                                  bool upKey,
                                                  bool downKey);

// Keyboard batch for the connection list. Both front ends map their
// native keys onto ConnectionListKey and let this classifier decide,
// so the semantics (including what the search box keeps) stay identical.
enum class ConnectionListKey
{
    Other,
    Up,
    Down,
    Home,
    End,
    PageUp,
    PageDown,
    SelectAll // Ctrl+A, already decoded by the front end
};

enum class ConnectionListKeyAction
{
    None,            // not ours: let the focused control handle it
    SingleSelectMove, // move current row, selection becomes that row only
    MoveCurrentOnly,  // move current row, selection set untouched (Ctrl+Up/Down)
    ExtendSelection,  // Shift+navigation: select anchor..target range
    SelectAllVisible, // Ctrl+A outside the search box
    ReorderProfile    // Ctrl+Alt+Up/Down, list focus only
};

// Search-box focus keeps the keys that edit text: Ctrl+A (select text)
// and Home/End (caret). Ctrl+Up/Down, Shift+Up/Down and PageUp/PageDown
// have no text-editing use in a single-line search box, so they act on
// the list even while typing.
ConnectionListKeyAction connectionListKeyAction(ConnectionListKey key,
                                                bool controlDown,
                                                bool altDown,
                                                bool shiftDown,
                                                bool searchFocused);

// Row after moving delta from current, clamped to the list. Returns -1
// for an empty list. An invalid current row lands on the first row when
// moving down and on the last row when moving up.
int clampedConnectionListRow(int currentRow, int itemCount, int delta);

// Inclusive anchor..target range, ascending, clamped to the list.
std::vector<int> connectionListRangeRows(int anchorRow, int targetRow, int itemCount);

// Shift-selection anchor state. The anchor is the current row when a
// Shift+navigation sequence starts; it stays fixed while the target
// moves, so reversing direction shrinks the range and crossing the
// anchor flips it (Explorer semantics). The selection becomes exactly
// the anchor..target range. A sequence is recognized by the current
// row still being the previous target; any other move or click makes
// the next Shift+navigation start a fresh anchor at the current row.
struct ConnectionListShiftSelection
{
    int anchorRow = -1;
    int targetRow = -1;
};

struct ConnectionListShiftSelectionResult
{
    int targetRow = -1;
    std::vector<int> selectedRows;
    ConnectionListShiftSelection state;
};

std::optional<ConnectionListShiftSelectionResult> extendConnectionListSelection(
    const ConnectionListShiftSelection &state,
    int currentRow,
    int itemCount,
    int targetRow);

std::vector<int> retainedSelectionRowsForProfiles(
    const std::vector<Profile> &visibleProfiles,
    const std::vector<std::wstring> &preferredProfileNames,
    bool allowFallbackSelection = true);

std::wstring duplicateProfileName(const std::wstring &profileName,
                                 const std::vector<std::wstring> &existingNames = {});

Profile duplicateProfileDraft(const Profile &profile,
                              const std::vector<std::wstring> &existingNames = {});

std::size_t repositoryTargetIndexForVisibleInsertIndex(
    const std::vector<Profile> &repositoryProfiles,
    const std::vector<Profile> &visibleProfiles,
    int insertIndex);

std::optional<int> targetSelectionIndex(int currentIndex, int itemCount, int delta);

// Connections table columns, in display order. The status dot lives in
// the Name cell; there is no separate status column.
enum class ConnectionListColumn
{
    Name,
    Address,
    User,
    Description
};

// View-only header sort: stable, case-insensitive, ties broken by name
// ascending in both directions. Address sorts by the first enabled
// address (host, then port); profiles without one sort last either way.
void sortConnectionListProfiles(std::vector<Profile> &profiles,
                                ConnectionListColumn column,
                                bool ascending);
