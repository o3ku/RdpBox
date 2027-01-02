#include "ConnectionListDialog.h"
#include "mfcui/FlatMessageDialog.h"

#include "common/ui/ConnectionListBehavior.h"
#include "DialogStyle.h"
#include "ProfileEditDialog.h"
#include "Win10Theme.h"

#include "common/profiles/ProfileRepository.h"

#include "resources/resource.h"

#include <uxtheme.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <iterator>

IMPLEMENT_DYNAMIC(ConnectionListDialog, CDialogEx)

namespace
{
// Display order matches ConnectionListColumn; the status dot is drawn
// in the Name cell and Description (last) absorbs the slack width.
enum
{
    kColumnName = 0,
    kColumnAddress,
    kColumnUser,
    kColumnDescription,
    kColumnCount
};
constexpr UINT_PTR kStatusTimerId = 1;
constexpr UINT kStatusTimerIntervalMs = 1000;
const int kDefaultColumnWidths[kColumnCount] = {150, 170, 100, 150};
// Narrowest the stretch column may be squeezed to when the dialog
// shrinks (DPI change); below that a horizontal scrollbar is honest.
constexpr int kMinimumDescriptionWidth = 60;

}

BEGIN_MESSAGE_MAP(ConnectionListDialog, CDialogEx)
    ON_EN_CHANGE(IDC_CONNECTION_SEARCH, &ConnectionListDialog::OnSearchChanged)
    ON_BN_CLICKED(IDC_CONNECTION_NEW, &ConnectionListDialog::OnNewClicked)
    ON_BN_CLICKED(IDC_CONNECTION_EDIT, &ConnectionListDialog::OnEditClicked)
    ON_BN_CLICKED(IDC_CONNECTION_DELETE, &ConnectionListDialog::OnDeleteClicked)
    ON_BN_CLICKED(IDC_CONNECTION_CONNECT, &ConnectionListDialog::OnConnectClicked)
    ON_BN_CLICKED(IDC_CONNECTION_DUPLICATE, &ConnectionListDialog::OnDuplicateClicked)
    ON_WM_MOUSEMOVE()
    ON_WM_LBUTTONUP()
    ON_WM_TIMER()
    ON_WM_DESTROY()
    ON_WM_SIZE()
    ON_WM_CTLCOLOR()
END_MESSAGE_MAP()

ConnectionListDialog::ConnectionListDialog(ProfileRepository *repo,
                                             const SessionStatesProvider &statesProvider,
                                             CWnd *parent)
    : CDialogEx(IDD_CONNECTION_DIALOG, parent)
    , m_repo(repo)
    , m_statesProvider(statesProvider)
{
    if (m_statesProvider) {
        m_sessionStates = m_statesProvider();
        m_connectedProfileNames = connectedProfileNamesForStates(m_sessionStates);
    }
}

ConnectionListDialog::~ConnectionListDialog() = default;

BOOL ConnectionListDialog::PreTranslateMessage(MSG *msg)
{
    // WM_SYSKEYDOWN included so Ctrl+Alt+Up/Down (reorder) is seen;
    // only keys the classifier claims are swallowed, Alt+F4 and friends
    // fall through untouched.
    if (msg && (msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN) && !m_draggingList) {
        const bool controlDown = (::GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool altDown = (::GetKeyState(VK_MENU) & 0x8000) != 0;
        const bool shiftDown = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;

        ConnectionListKey key = ConnectionListKey::Other;
        switch (msg->wParam) {
        case VK_UP: key = ConnectionListKey::Up; break;
        case VK_DOWN: key = ConnectionListKey::Down; break;
        case VK_HOME: key = ConnectionListKey::Home; break;
        case VK_END: key = ConnectionListKey::End; break;
        case VK_PRIOR: key = ConnectionListKey::PageUp; break;
        case VK_NEXT: key = ConnectionListKey::PageDown; break;
        case 'A': key = ConnectionListKey::SelectAll; break;
        default: break;
        }
        if (key != ConnectionListKey::Other
            && handleListKey(key, controlDown, altDown, shiftDown)) {
            return TRUE;
        }

        if (msg->message != WM_KEYDOWN)
            return CDialogEx::PreTranslateMessage(msg);

        if (msg->wParam == VK_ESCAPE && searchHasText()) {
            clearSearchFilter();
            return TRUE;
        }
        // Space toggles the current row wherever focus is in this dialog
        // (search box included), so it never lands in the search text.
        // Modified Space keeps its original meaning. Swallowing the
        // key-down also keeps WM_CHAR from being generated. Note this
        // overrides Space-as-button-activation while a button has focus.
        if (msg->wParam == VK_SPACE) {
            const bool hasModifiers = controlDown || altDown || shiftDown;
            if (!hasModifiers) {
                const bool isAutoRepeat = (msg->lParam & (1L << 30)) != 0;
                if (shouldToggleSelectionOnSpace(hasModifiers, true, isAutoRepeat))
                    toggleCurrentRowSelection();
                return TRUE;
            }
        }
        if (isListFocused()) {
            if (msg->wParam == VK_DELETE) {
                OnDeleteClicked();
                return TRUE;
            }
            if (msg->wParam == VK_F2) {
                OnEditClicked();
                return TRUE;
            }
        }
    }

    return CDialogEx::PreTranslateMessage(msg);
}

void ConnectionListDialog::DoDataExchange(CDataExchange *dx)
{
    CDialogEx::DoDataExchange(dx);
    DDX_Text(dx, IDC_CONNECTION_SEARCH, m_searchText);
    DDX_Control(dx, IDC_CONNECTION_SEARCH, m_searchEdit);
    DDX_Control(dx, IDC_CONNECTION_NEW, m_btnNew);
    DDX_Control(dx, IDC_CONNECTION_EDIT, m_btnEdit);
    DDX_Control(dx, IDC_CONNECTION_DUPLICATE, m_btnDuplicate);
    DDX_Control(dx, IDC_CONNECTION_DELETE, m_btnDelete);
    DDX_Control(dx, IDC_CONNECTION_CONNECT, m_btnConnect);
}


BOOL ConnectionListDialog::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    DialogStyle::clipChildren(this);

    m_dialogBrush.CreateSolidBrush(Win10Theme::kSurface);

    DialogStyle::makeFlatOwnerDraw(m_btnNew);
    DialogStyle::makeFlatOwnerDraw(m_btnEdit);
    DialogStyle::makeFlatOwnerDraw(m_btnDuplicate);
    DialogStyle::makeFlatOwnerDraw(m_btnDelete);
    DialogStyle::makeFlatOwnerDraw(m_btnConnect, true);
    m_btnDelete.setDanger(true);

    if (CWnd *placeholder = GetDlgItem(IDC_CONNECTION_LIST)) {
        // Owner-drawn table over the placeholder Static: header, rows
        // and border in one double-buffered paint (see
        // ConnectionsTableCtrl). Explorer theme only for the native
        // scrollbars' flat look.
        (m_table.SubclassWindow)(placeholder->GetSafeHwnd());
        ::SetWindowTheme(m_table.GetSafeHwnd(), L"Explorer", nullptr);
        m_table.setColumns(
            {L"Name", L"Address", L"User", L"Description"},
            {kDefaultColumnWidths[kColumnName],
             kDefaultColumnWidths[kColumnAddress],
             kDefaultColumnWidths[kColumnUser],
             kDefaultColumnWidths[kColumnDescription]});
        m_table.onSelectionChanged = [this]() { updateButtonStates(); };
        m_table.onColumnClicked = [this](int column) {
            onTableColumnClicked(column);
        };
        m_table.onItemDoubleClicked = [this](int row) {
            UNREFERENCED_PARAMETER(row);
            OnConnectClicked();
        };
        m_table.onItemRightClicked = [this](int row, CPoint screenPoint) {
            UNREFERENCED_PARAMETER(row);
            enum
            {
                kMenuConnect = 1,
                kMenuEdit,
                kMenuDuplicate,
                kMenuDelete
            };
            CMenu menu;
            if (!menu.CreatePopupMenu())
                return;
            menu.AppendMenu(MF_STRING, kMenuConnect, L"Connect");
            menu.AppendMenu(MF_SEPARATOR);
            menu.AppendMenu(MF_STRING, kMenuEdit, L"Edit");
            menu.AppendMenu(MF_STRING, kMenuDuplicate, L"Duplicate");
            menu.AppendMenu(MF_STRING, kMenuDelete, L"Delete");
            switch (menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON,
                                        screenPoint.x, screenPoint.y, this)) {
            case kMenuConnect: OnConnectClicked(); break;
            case kMenuEdit: OnEditClicked(); break;
            case kMenuDuplicate: OnDuplicateClicked(); break;
            case kMenuDelete: OnDeleteClicked(); break;
            default: break;
            }
        };
        m_table.onBeginDrag = [this](int row, CPoint screenPoint) {
            beginListDrag(row, screenPoint);
        };
        m_table.tooltipText = [this](int row, int column) {
            return tableTooltipText(row, column);
        };
    }

    // No native cue banner: SearchEdit draws its own placeholder so it
    // respects the icon margin (cue banner text ignores EM_SETMARGINS).
    m_searchEdit.ModifyStyleEx(WS_EX_CLIENTEDGE, 0, SWP_FRAMECHANGED);
    m_searchEdit.applyIconMargin();

    if (m_repo)
        refreshList(m_repo->profiles());
    // After the first refresh, so the vertical-scrollbar allowance in
    // the available width matches the actual row count.
    applyInitialColumnWidths();

    if (m_statesProvider)
        SetTimer(kStatusTimerId, kStatusTimerIntervalMs, nullptr);

    updateButtonStates();
    return TRUE;
}

HBRUSH ConnectionListDialog::OnCtlColor(CDC *dc, CWnd *window, UINT ctlColor)
{
    if (HBRUSH brush = DialogStyle::ctlColor(dc, window, ctlColor, m_dialogBrush))
        return brush;
    return CDialogEx::OnCtlColor(dc, window, ctlColor);
}

void ConnectionListDialog::OnOK()
{
    OnConnectClicked();
}

void ConnectionListDialog::OnCancel()
{
    if (m_draggingList)
        endListDrag(false);
    CDialogEx::OnCancel();
}

void ConnectionListDialog::OnClose()
{
    if (m_draggingList)
        endListDrag(false);
    CDialogEx::OnCancel();
}

void ConnectionListDialog::OnSearchChanged()
{
    const std::vector<std::wstring> selectedNames = visibleSelectedNames();
    UpdateData(TRUE);
    if (m_repo)
        refreshList(m_repo->search(m_searchText.GetString()));
    selectProfilesByName(selectedNames);
}

std::vector<std::wstring> ConnectionListDialog::existingNames() const
{
    std::vector<std::wstring> names;
    if (m_repo) {
        for (const Profile &profile : m_repo->profiles())
            names.push_back(profile.name);
    }
    return names;
}

void ConnectionListDialog::setProfileEditedCallback(ProfileEditedCallback callback)
{
    m_profileEdited = std::move(callback);
}

void ConnectionListDialog::OnNewClicked()
{
    ProfileEditDialog dialog(this);
    dialog.setExistingNames(existingNames());
    if (dialog.DoModal() != IDOK)
        return;

    if (m_repo) {
        if (!m_repo->addProfile(dialog.profile())) {
            showNameConflictMessage(dialog.profile().name.c_str());
            return;
        }
        refreshList(m_repo->search(m_searchText.GetString()));
        selectProfilesByName({dialog.profile().name});
    }
}

void ConnectionListDialog::OnEditClicked()
{
    const Profile cur = currentProfile();
    if (!cur.isValid())
        return;

    ProfileEditDialog dialog(this);
    dialog.setProfile(cur);
    dialog.setExistingNames(existingNames());
    if (dialog.DoModal() != IDOK)
        return;

    if (m_repo) {
        if (!m_repo->updateProfile(cur.name, dialog.profile())) {
            showNameConflictMessage(dialog.profile().name.c_str());
            return;
        }
        if (m_profileEdited)
            m_profileEdited(cur, dialog.profile());
        refreshList(m_repo->search(m_searchText.GetString()));
        selectProfilesByName({dialog.profile().name});
    }
}

void ConnectionListDialog::OnDeleteClicked()
{
    const auto indices = selectedIndices();
    if (indices.empty())
        return;

    const int count = static_cast<int>(indices.size());
    CString message;
    if (count == 1)
        message = L"Delete this connection?";
    else
        message.Format(L"Delete %d connections?", count);

    if (flatMessageBox(this, message, L"Delete Connection", MB_YESNO | MB_ICONQUESTION) != IDYES)
        return;

    if (!m_repo)
        return;

    std::vector<std::wstring> names;
    for (int idx : indices) {
        if (idx >= 0 && idx < static_cast<int>(m_currentProfiles.size()))
            names.push_back(m_currentProfiles[idx].name);
    }
    for (const std::wstring &name : names)
        m_repo->removeProfile(name);

    refreshList(m_repo->search(m_searchText.GetString()));
    if (m_table.itemCount() > 0)
        selectSingleRow(std::min(indices.front(), m_table.itemCount() - 1));
}

void ConnectionListDialog::OnConnectClicked()
{
    const auto indices = selectedIndices();
    if (indices.empty())
        return;

    if (!m_repo)
        return;

    m_selectedProfileNames =
        connectableProfileNamesForSelection(m_currentProfiles, indices, m_connectedProfileNames);

    if (m_selectedProfileNames.empty()) {
        if (!indices.empty())
            flatMessageBox(this, L"Selected connections are already connected.",
                       L"Connect", MB_OK | MB_ICONINFORMATION);
        return;
    }

    CDialogEx::OnOK();
}

void ConnectionListDialog::OnDuplicateClicked()
{
    const auto indices = selectedIndices();
    if (indices.empty() || !m_repo)
        return;

    m_currentProfiles = m_repo->search(m_searchText.GetString());
    std::vector<std::wstring> takenNames;
    for (const Profile &profile : m_repo->profiles())
        takenNames.push_back(profile.name);
    std::vector<std::wstring> createdNames;
    for (int idx : indices) {
        if (idx < 0 || idx >= static_cast<int>(m_currentProfiles.size()))
            continue;

        Profile dup = duplicateProfileDraft(m_currentProfiles[idx], takenNames);

        if (m_repo->addProfile(dup)) {
            takenNames.push_back(dup.name);
            createdNames.push_back(dup.name);
        } else {
            showNameConflictMessage(dup.name.c_str());
        }
    }

    refreshList(m_repo->search(m_searchText.GetString()));
    selectProfilesByName(createdNames);
}

std::vector<std::wstring> ConnectionListDialog::selectedProfileNames() const
{
    return m_selectedProfileNames;
}

void ConnectionListDialog::refreshList(const std::vector<Profile> &profiles)
{
    m_currentProfiles = profiles;
    if (m_sortColumn >= 0) {
        // View-only sort; repository order (drag/keyboard reorder)
        // is untouched underneath.
        sortConnectionListProfiles(
            m_currentProfiles,
            static_cast<ConnectionListColumn>(m_sortColumn),
            m_sortAscending);
    }
    m_shiftSelection = {};
    std::vector<ConnectionsTableCtrl::Row> rows;
    rows.reserve(m_currentProfiles.size());
    for (const Profile &profile : m_currentProfiles) {
        ConnectionsTableCtrl::Row row;
        row.cells[kColumnName] = profile.name;
        // First enabled address (port only when non-default) plus a
        // (+N) count of further enabled fallbacks.
        row.cells[kColumnAddress] = profileAddressSummary(profile);
        row.cells[kColumnUser] = profile.username;
        row.cells[kColumnDescription] = profile.description;
        // Status dot before the name (no status column): green
        // connected, orange connecting, gray otherwise. The exact
        // state is the Name cell's tooltip.
        const ConnectionSessionPhase phase =
            connectionListPhaseForProfile(profile.name, m_sessionStates);
        row.dotColor = Win10Theme::kStatusDisconnected;
        if (phase == ConnectionSessionPhase::Connected)
            row.dotColor = Win10Theme::kStatusConnected;
        else if (phase == ConnectionSessionPhase::Connecting)
            row.dotColor = Win10Theme::kStatusConnecting;
        rows.push_back(std::move(row));
    }
    m_table.setEmptyHint(m_searchText.IsEmpty()
        ? L"No connections yet \u2014 click New to add one."
        : L"No connections match the search.");
    m_table.setRows(std::move(rows));
    if (m_table.itemCount() > 0 && m_table.selectedCount() == 0)
        selectSingleRow(0);
    // Row count changes can toggle the vertical scrollbar, which
    // would leave a blank strip (or a horizontal scrollbar) unless
    // the last column absorbs its width.
    if (m_columnsReady)
        fitLastColumnToWidth(true);
    updateButtonStates();
}

void ConnectionListDialog::updateButtonStates()
{
    const ConnectionListButtonState state =
        connectionListButtonState(m_currentProfiles, selectedIndices(), m_connectedProfileNames);

    CWnd *editButton = GetDlgItem(IDC_CONNECTION_EDIT);
    CWnd *deleteButton = GetDlgItem(IDC_CONNECTION_DELETE);
    CWnd *connectButton = GetDlgItem(IDC_CONNECTION_CONNECT);
    CWnd *duplicateButton = GetDlgItem(IDC_CONNECTION_DUPLICATE);

    if (editButton)
        editButton->EnableWindow(state.editEnabled);
    if (deleteButton)
        deleteButton->EnableWindow(state.deleteEnabled);
    if (connectButton)
        connectButton->EnableWindow(state.connectEnabled);
    if (duplicateButton)
        duplicateButton->EnableWindow(state.duplicateEnabled);
}

Profile ConnectionListDialog::currentProfile() const
{
    const std::vector<int> indices = selectedIndices();
    if (indices.empty())
        return {};
    const int idx = indices.front();
    if (idx < 0 || idx >= static_cast<int>(m_currentProfiles.size()))
        return {};
    return m_currentProfiles[static_cast<std::size_t>(idx)];
}

void ConnectionListDialog::showNameConflictMessage(const CString &name)
{
    CString message;
    message.Format(L"Connection name \"%s\" already exists.", static_cast<LPCWSTR>(name));
    flatMessageBox(this, message, L"Duplicate Connection Name", MB_OK | MB_ICONWARNING);
}

std::vector<int> ConnectionListDialog::selectedIndices() const
{
    return m_table.selectedIndices();
}

void ConnectionListDialog::OnMouseMove(UINT flags, CPoint point)
{
    if (m_draggingList) {
        CPoint screenPoint(point);
        ClientToScreen(&screenPoint);
        updateListDrag(screenPoint);
        return;
    }

    CDialogEx::OnMouseMove(flags, point);
}

void ConnectionListDialog::OnLButtonUp(UINT flags, CPoint point)
{
    if (m_draggingList) {
        endListDrag(true);
        return;
    }

    CDialogEx::OnLButtonUp(flags, point);
}

void ConnectionListDialog::beginListDrag(int itemIndex, CPoint point)
{
    if (!m_repo || itemIndex < 0 || itemIndex >= static_cast<int>(m_currentProfiles.size()))
        return;
    m_draggingList = true;
    m_dragSourceIndex = itemIndex;
    m_dragInsertIndex = itemIndex;
    m_dragImage = m_table.createDragImage(itemIndex);
    if (m_dragImage) {
        m_dragImage->BeginDrag(0, CPoint(12, 12));
        m_dragImage->DragEnter(GetDesktopWindow(), point);
    }
    ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
    SetCapture();
    updateListDrag(point);
}

void ConnectionListDialog::updateListDrag(CPoint screenPoint)
{
    if (!m_draggingList)
        return;
    m_dragInsertIndex = insertIndexForScreenPoint(screenPoint);
    if (m_dragImage)
        m_dragImage->DragMove(screenPoint);
    ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
    m_table.setDragState(m_dragSourceIndex, m_dragInsertIndex);
}

void ConnectionListDialog::endListDrag(bool commit)
{
    m_table.setDragState(-1, -1);

    if (m_dragImage) {
        m_dragImage->DragLeave(GetDesktopWindow());
        m_dragImage->EndDrag();
        delete m_dragImage;
        m_dragImage = nullptr;
    }

    if (GetCapture() == this)
        ReleaseCapture();

    const bool canCommit =
        commit && m_repo
        && m_dragSourceIndex >= 0
        && m_dragSourceIndex < static_cast<int>(m_currentProfiles.size())
        && m_dragInsertIndex >= 0;

    std::wstring movedName;
    if (canCommit)
        movedName = m_currentProfiles[static_cast<size_t>(m_dragSourceIndex)].name;

    if (canCommit) {
        const std::size_t targetIndex = repositoryTargetIndexForVisibleInsertIndex(m_dragInsertIndex);
        if (m_repo->moveProfile(movedName, targetIndex)) {
            refreshList(m_repo->search(m_searchText.GetString()));
            selectProfilesByName({movedName});
        }
    }

    m_draggingList = false;
    m_dragSourceIndex = -1;
    m_dragInsertIndex = -1;
}

int ConnectionListDialog::insertIndexForScreenPoint(CPoint screenPoint) const
{
    if (m_table.itemCount() <= 0)
        return 0;
    CPoint clientPoint(screenPoint);
    ::ScreenToClient(m_table.GetSafeHwnd(), &clientPoint);
    int row = -1;
    int column = -1;
    m_table.hitTest(clientPoint, row, column);
    if (row < 0) {
        CRect firstRect;
        if (m_table.rowRect(0, firstRect) && clientPoint.y < firstRect.top)
            return 0;
        return m_table.itemCount();
    }
    CRect itemRect;
    m_table.rowRect(row, itemRect);
    const int topThreshold = itemRect.top + itemRect.Height() / 3;
    const int bottomThreshold = itemRect.bottom - itemRect.Height() / 3;
    if (m_dragSourceIndex >= 0) {
        if (row > m_dragSourceIndex)
            return clientPoint.y < topThreshold ? row : row + 1;
        if (row < m_dragSourceIndex)
            return clientPoint.y > bottomThreshold ? row + 1 : row;
    }
    return clientPoint.y < itemRect.CenterPoint().y ? row : row + 1;
}

std::size_t ConnectionListDialog::repositoryTargetIndexForVisibleInsertIndex(int insertIndex) const
{
    if (!m_repo || m_currentProfiles.empty())
        return 0;

    return ::repositoryTargetIndexForVisibleInsertIndex(m_repo->profiles(), m_currentProfiles, insertIndex);
}

void ConnectionListDialog::OnTimer(UINT_PTR eventId)
{
    if (eventId == kStatusTimerId && m_statesProvider) {
        std::vector<ConnectionSessionState> states = m_statesProvider();
        if (states != m_sessionStates) {
            m_sessionStates.swap(states);
            m_connectedProfileNames = connectedProfileNamesForStates(m_sessionStates);
            refreshStatusDots(states);
        }
        return;
    }

    CDialogEx::OnTimer(eventId);
}


void ConnectionListDialog::applyInitialColumnWidths()
{
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    const int available = m_table.availableColumnWidth();

    int persisted[kColumnCount];
    bool hasPersisted = true;
    bool persistedAreDefaults = true;
    CWinApp *app = AfxGetApp();
    for (int col = 0; col < kColumnCount; ++col) {
        CString key;
        key.Format(L"ColV2_%d", col);
        persisted[col] = app ? app->GetProfileInt(L"Connections", key, -1) : -1;
        if (persisted[col] < 0)
            hasPersisted = false;
        if (persisted[col] != kDefaultColumnWidths[col])
            persistedAreDefaults = false;
    }

    if (hasPersisted && !persistedAreDefaults) {
        // The user sized columns before: keep them, only let the last
        // column absorb a blank strip so the table still fills the
        // width. A wider-than-client layout (their choice, horizontal
        // scrollbar and all) is left alone.
        int total = 0;
        for (int col = 0; col < kColumnCount; ++col) {
            int width = persisted[col];
            if (col == kColumnDescription)
                width = std::max(width, Win10Theme::scale(
                    kMinimumDescriptionWidth, dpi));
            m_table.setColumnWidth(col, width);
            total += width;
        }
        if (total < available)
            m_table.setColumnWidth(kColumnDescription,
                m_table.columnWidth(kColumnDescription) + (available - total));
    } else {
        // First run (or widths saved by an older version that never
        // filled the width): scale the default proportions so the
        // columns exactly fill the available width.
        int defaultTotal = 0;
        for (int width : kDefaultColumnWidths)
            defaultTotal += width;
        int assigned = 0;
        for (int col = 0; col < kColumnCount - 1; ++col) {
            const int width = ::MulDiv(kDefaultColumnWidths[col],
                                       available, defaultTotal);
            m_table.setColumnWidth(col, width);
            assigned += width;
        }
        m_table.setColumnWidth(kColumnDescription, available - assigned);
    }
    m_columnsReady = true;
}

void ConnectionListDialog::fitLastColumnToWidth(bool scrollbarToggleOnly)
{
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    const int available = m_table.availableColumnWidth();
    int total = 0;
    for (int col = 0; col < kColumnCount; ++col)
        total += m_table.columnWidth(col);
    const int delta = available - total;
    if (delta == 0)
        return;
    if (scrollbarToggleOnly
        && std::abs(delta) > ::GetSystemMetricsForDpi(SM_CXVSCROLL, dpi) + 2)
        return;
    const int descriptionWidth = m_table.columnWidth(kColumnDescription) + delta;
    const int minimum = Win10Theme::scale(kMinimumDescriptionWidth, dpi);
    if (descriptionWidth >= minimum)
        m_table.setColumnWidth(kColumnDescription, descriptionWidth);
}

void ConnectionListDialog::OnSize(UINT type, int cx, int cy)
{
    CDialogEx::OnSize(type, cx, cy);
    // Fixed-size dialog, so this is the DPI-change path: the last
    // column absorbs the width change and the table stays filled.
    if (m_columnsReady)
        fitLastColumnToWidth(false);
}

void ConnectionListDialog::OnDestroy()
{
    KillTimer(kStatusTimerId);
    if (CWinApp *app = AfxGetApp()) {
        for (int col = 0; col < kColumnCount; ++col) {
            CString key;
            key.Format(L"ColV2_%d", col);
            app->WriteProfileInt(L"Connections", key, m_table.columnWidth(col));
        }
    }
    CDialogEx::OnDestroy();
}

void ConnectionListDialog::refreshStatusDots(const std::vector<ConnectionSessionState> &previous)
{
    const int count = std::min(m_table.itemCount(),
                               static_cast<int>(m_currentProfiles.size()));
    for (int i = 0; i < count; ++i) {
        const auto &name = m_currentProfiles[static_cast<std::size_t>(i)].name;
        const ConnectionSessionPhase phase =
            connectionListPhaseForProfile(name, m_sessionStates);
        if (phase != connectionListPhaseForProfile(name, previous)) {
            COLORREF dotColor = Win10Theme::kStatusDisconnected;
            if (phase == ConnectionSessionPhase::Connected)
                dotColor = Win10Theme::kStatusConnected;
            else if (phase == ConnectionSessionPhase::Connecting)
                dotColor = Win10Theme::kStatusConnecting;
            m_table.setRowDotColor(i, dotColor);
        }
    }
    updateButtonStates();
}

void ConnectionListDialog::onTableColumnClicked(int column)
{
    if (column < 0 || column >= kColumnCount)
        return;
    if (m_sortColumn == column)
        m_sortAscending = !m_sortAscending;
    else {
        m_sortColumn = column;
        m_sortAscending = true;
    }
    m_table.setSortIndicator(m_sortColumn, m_sortAscending);
    const std::vector<std::wstring> selectedNames = visibleSelectedNames();
    if (m_repo)
        refreshList(m_repo->search(m_searchText.GetString()));
    selectProfilesByName(selectedNames);
}

std::wstring ConnectionListDialog::tableTooltipText(int row, int column) const
{
    if (row < 0 || row >= static_cast<int>(m_currentProfiles.size()))
        return {};
    const Profile &profile = m_currentProfiles[static_cast<std::size_t>(row)];
    switch (column) {
    case kColumnName: {
        std::wstring tip = connectionListStatusText(profile.name, m_sessionStates);
        return tip.empty() ? L"Disconnected" : tip;
    }
    case kColumnAddress: {
        std::wstring tip;
        for (const std::wstring &line : profileAddressLines(profile)) {
            if (!tip.empty())
                tip += L"\r\n";
            tip += line;
        }
        return tip;
    }
    case kColumnUser:
        return profile.username;
    case kColumnDescription:
        return profile.description;
    default:
        return {};
    }
}

void ConnectionListDialog::selectProfilesByName(const std::vector<std::wstring> &names)
{
    const std::vector<int> rows = retainedSelectionRowsForProfiles(m_currentProfiles, names);
    if (rows.empty())
        return;
    m_table.clearSelection();
    for (int row : rows)
        m_table.setSelected(row, true);
    m_table.setCurrentRow(rows.back());
    m_table.setSelectionMark(rows.back());
    m_table.ensureVisible(rows.back());
    updateButtonStates();
}

void ConnectionListDialog::selectSingleRow(int row)
{
    if (row < 0 || row >= m_table.itemCount())
        return;
    m_table.selectOnlyRow(row);
    m_table.ensureVisible(row);
    updateButtonStates();
}

void ConnectionListDialog::clearSearchFilter()
{
    if (CEdit *search = static_cast<CEdit *>(GetDlgItem(IDC_CONNECTION_SEARCH))) {
        search->SetWindowText(L"");
        // WM_SETTEXT does not send EN_CHANGE (that notification is for
        // user edits only), so re-filter explicitly; OnSearchChanged
        // also syncs m_searchText and restores the visible selection,
        // exactly like deleting the text by hand.
        OnSearchChanged();
    }
}

bool ConnectionListDialog::searchHasText() const
{
    CEdit *search = static_cast<CEdit *>(GetDlgItem(IDC_CONNECTION_SEARCH));
    CString text;
    if (search)
        search->GetWindowText(text);
    return !text.IsEmpty();
}

bool ConnectionListDialog::isListFocused() const
{
    CWnd *list = GetDlgItem(IDC_CONNECTION_LIST);
    CWnd *focus = CWnd::GetFocus();
    return list && list->GetSafeHwnd() && focus && focus->GetSafeHwnd() == list->GetSafeHwnd();
}

bool ConnectionListDialog::isSearchFocused() const
{
    CWnd *search = GetDlgItem(IDC_CONNECTION_SEARCH);
    CWnd *focus = CWnd::GetFocus();
    return search && search->GetSafeHwnd() && focus
        && focus->GetSafeHwnd() == search->GetSafeHwnd();
}

std::vector<std::wstring> ConnectionListDialog::visibleSelectedNames() const
{
    std::vector<std::wstring> names;
    for (int idx : selectedIndices()) {
        if (idx >= 0 && idx < static_cast<int>(m_currentProfiles.size()))
            names.push_back(m_currentProfiles[static_cast<std::size_t>(idx)].name);
    }
    return names;
}

int ConnectionListDialog::currentRowIndex() const
{
    int currentIndex = m_table.currentRow();
    if (currentIndex < 0)
        currentIndex = m_table.selectionMark();
    if (currentIndex < 0) {
        const std::vector<int> indices = selectedIndices();
        if (!indices.empty())
            currentIndex = indices.front();
    }
    return currentIndex;
}

void ConnectionListDialog::setCurrentRowOnly(int row)
{
    // Current row and selection mark move; selection is untouched,
    // so a Space-built multi-selection survives Ctrl+Up/Down.
    m_table.setCurrentRow(row);
    m_table.setSelectionMark(row);
    m_table.ensureVisible(row);
}

bool ConnectionListDialog::moveCurrentSelectionBy(int delta)
{
    if (delta == 0)
        return false;

    if (m_table.itemCount() <= 0)
        return false;

    const std::optional<int> targetIndex = targetSelectionIndex(
        currentRowIndex(), static_cast<int>(m_currentProfiles.size()), delta);
    if (!targetIndex.has_value())
        return false;

    selectSingleRow(*targetIndex);
    return true;
}

void ConnectionListDialog::toggleCurrentRowSelection()
{
    const int currentIndex = m_table.currentRow();
    if (currentIndex < 0)
        return;
    m_table.setSelected(currentIndex, !m_table.isSelected(currentIndex));
    updateButtonStates();
}

bool ConnectionListDialog::moveSelectedProfileBy(int delta)
{
    const std::vector<int> indices = selectedIndices();
    if (!m_repo || indices.size() != 1)
        return false;

    const int currentRow = indices.front();
    const std::optional<int> targetRow =
        targetSelectionIndex(currentRow, static_cast<int>(m_currentProfiles.size()), delta);
    if (!targetRow.has_value())
        return false;

    const std::wstring movedName = m_currentProfiles[static_cast<std::size_t>(currentRow)].name;
    const int insertIndex = delta > 0 ? *targetRow + 1 : *targetRow;
    if (!m_repo->moveProfile(movedName, repositoryTargetIndexForVisibleInsertIndex(insertIndex)))
        return false;

    refreshList(m_repo->search(m_searchText.GetString()));
    selectProfilesByName({movedName});
    return true;
}

bool ConnectionListDialog::handleListKey(ConnectionListKey key,
                                         bool controlDown,
                                         bool altDown,
                                         bool shiftDown)
{
    const ConnectionListKeyAction action =
        connectionListKeyAction(key, controlDown, altDown, shiftDown, isSearchFocused());
    if (action == ConnectionListKeyAction::None)
        return false;

    const int itemCount = m_table.itemCount();
    const int currentRow = currentRowIndex();
    const int pageSize = m_table.countPerPage();

    // Target row for navigation actions. Up/Down single-select keeps
    // the old no-clamp behavior (at the edge nothing changes, including
    // a multi-selection); page and edge moves clamp onto the list.
    int delta = 0;
    bool clampTarget = true;
    switch (key) {
    case ConnectionListKey::Up: delta = -1; clampTarget = false; break;
    case ConnectionListKey::Down: delta = 1; clampTarget = false; break;
    case ConnectionListKey::PageUp: delta = -pageSize; break;
    case ConnectionListKey::PageDown: delta = pageSize; break;
    default: break;
    }
    const int targetRow = key == ConnectionListKey::Home ? 0
        : key == ConnectionListKey::End                ? itemCount - 1
        : clampTarget ? clampedConnectionListRow(currentRow, itemCount, delta)
                      : currentRow + delta;

    switch (action) {
    case ConnectionListKeyAction::SingleSelectMove:
        if (targetRow >= 0 && targetRow < itemCount)
            selectSingleRow(targetRow);
        break;
    case ConnectionListKeyAction::MoveCurrentOnly:
        if (targetRow >= 0 && targetRow < itemCount)
            setCurrentRowOnly(targetRow);
        break;
    case ConnectionListKeyAction::ExtendSelection: {
        const auto result =
            extendConnectionListSelection(m_shiftSelection, currentRow, itemCount, targetRow);
        if (result.has_value()) {
            m_shiftSelection = result->state;
            m_table.clearSelection();
            for (int row : result->selectedRows)
                m_table.setSelected(row, true);
            setCurrentRowOnly(result->targetRow);
            updateButtonStates();
        }
        break;
    }
    case ConnectionListKeyAction::SelectAllVisible:
        for (int i = 0; i < itemCount; ++i)
            m_table.setSelected(i, true);
        updateButtonStates();
        break;
    case ConnectionListKeyAction::ReorderProfile: {
        const std::optional<int> reorderDelta = reorderDeltaForConnectionList(
            controlDown, altDown, shiftDown,
            key == ConnectionListKey::Up, key == ConnectionListKey::Down);
        if (reorderDelta.has_value())
            moveSelectedProfileBy(*reorderDelta);
        break;
    }
    case ConnectionListKeyAction::None:
        break;
    }
    return true;
}
