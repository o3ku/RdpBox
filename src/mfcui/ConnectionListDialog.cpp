#include "ConnectionListDialog.h"
#include "mfcui/FlatMessageDialog.h"

#include "common/ui/ConnectionListBehavior.h"
#include "DialogStyle.h"
#include "ProfileEditDialog.h"
#include "Win10Theme.h"

#include "common/profiles/ProfileRepository.h"

#include "resources/resource.h"

#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <iterator>

IMPLEMENT_DYNAMIC(ConnectionListDialog, CDialogEx)

BEGIN_MESSAGE_MAP(ModernListHeader, CHeaderCtrl)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_MESSAGE(HDM_LAYOUT, &ModernListHeader::OnLayout)
END_MESSAGE_MAP()

LRESULT ModernListHeader::OnLayout(WPARAM wParam, LPARAM lParam)
{
    const LRESULT result = Default();
    auto *layout = reinterpret_cast<HDLAYOUT *>(lParam);
    if (layout && layout->pwpos && layout->prc) {
        // Taller than the themed default so the labels breathe; going
        // through HDM_LAYOUT (not just SetWindowPos) keeps the list
        // view's first-row offset in step with the header height.
        const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
        const int height = Win10Theme::scale(28, dpi);
        layout->prc->top += height - layout->pwpos->cy;
        layout->pwpos->cy = height;
    }
    return result;
}

BOOL ModernListHeader::OnEraseBkgnd(CDC *dc)
{
    UNREFERENCED_PARAMETER(dc);
    return TRUE;  // OnPaint fills everything
}

void ModernListHeader::OnPaint()
{
    CPaintDC dc(this);
    CRect clientRect;
    GetClientRect(&clientRect);
    dc.FillSolidRect(clientRect, Win10Theme::kSurface);

    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    if (CFont *font = GetFont())
        dc.SelectObject(font);
    dc.SetBkMode(TRANSPARENT);
    dc.SetTextColor(Win10Theme::kTextSubtle);

    const int count = GetItemCount();
    for (int i = 0; i < count; ++i) {
        CRect itemRect;
        if (!GetItemRect(i, &itemRect))
            continue;
        HDITEM item = {};
        wchar_t text[128] = {};
        item.mask = HDI_TEXT | HDI_FORMAT;
        item.pszText = text;
        item.cchTextMax = static_cast<int>(std::size(text));
        if (!GetItem(i, &item))
            continue;
        // Small-caps feel: header labels render uppercase in the
        // secondary color, quieter than the row text below.
        for (wchar_t *p = text; *p; ++p)
            *p = static_cast<wchar_t>(std::towupper(*p));
        CRect textRect(itemRect);
        textRect.left += Win10Theme::scale(8, dpi);
        textRect.right -= Win10Theme::scale(4, dpi);
        dc.DrawTextW(text, &textRect,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (i == m_sortColumn) {
            // Small filled triangle at the column's right edge.
            const int cx = itemRect.right - Win10Theme::scale(10, dpi);
            const int cy = itemRect.CenterPoint().y;
            const int half = Win10Theme::scale(4, dpi);
            const int dir = m_sortAscending ? -1 : 1;
            CBrush brush(Win10Theme::kTextSubtle);
            CBrush *oldBrush = dc.SelectObject(&brush);
            CPen pen(PS_SOLID, 1, Win10Theme::kTextSubtle);
            CPen *oldPen = dc.SelectObject(&pen);
            const CPoint points[3] = {
                CPoint(cx - half, cy - dir * half / 2),
                CPoint(cx + half, cy - dir * half / 2),
                CPoint(cx, cy + dir * half / 2),
            };
            dc.Polygon(points, 3);
            dc.SelectObject(oldPen);
            dc.SelectObject(oldBrush);
        }
    }

    CPen bottom(PS_SOLID, 1, Win10Theme::kBorder);
    CPen *oldPen = dc.SelectObject(&bottom);
    dc.MoveTo(clientRect.left, clientRect.bottom - 1);
    dc.LineTo(clientRect.right, clientRect.bottom - 1);
    dc.SelectObject(oldPen);
}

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
constexpr int kHeaderHeight = 28;   // at 96 dpi
constexpr int kRowHeight = 25;      // at 96 dpi

// Width the columns may occupy without a horizontal scrollbar or a
// blank strip on the right: the list window minus its 1px borders,
// minus the vertical scrollbar when the rows overflow. Computed
// from the item count rather than the client rect, whose width
// depends on whether the scrollbar has already appeared.
int listAvailableWidth(CListCtrl &list, UINT dpi)
{
    CRect windowRect;
    list.GetWindowRect(&windowRect);
    int width = windowRect.Width() - 2;
    CRect clientRect;
    list.GetClientRect(&clientRect);
    const int contentHeight = Win10Theme::scale(kHeaderHeight, dpi)
        + list.GetItemCount() * Win10Theme::scale(kRowHeight, dpi);
    if (contentHeight > clientRect.Height())
        width -= ::GetSystemMetricsForDpi(SM_CXVSCROLL, dpi);
    return width;
}
}

BEGIN_MESSAGE_MAP(ConnectionListDialog, CDialogEx)
    ON_EN_CHANGE(IDC_CONNECTION_SEARCH, &ConnectionListDialog::OnSearchChanged)
    ON_NOTIFY(NM_DBLCLK, IDC_CONNECTION_LIST, &ConnectionListDialog::OnItemDoubleClicked)
    ON_NOTIFY(NM_RCLICK, IDC_CONNECTION_LIST, &ConnectionListDialog::OnItemRightClicked)
    ON_NOTIFY(LVN_BEGINDRAG, IDC_CONNECTION_LIST, &ConnectionListDialog::OnBeginDragList)
    ON_NOTIFY(LVN_COLUMNCLICK, IDC_CONNECTION_LIST, &ConnectionListDialog::OnColumnClicked)
    ON_NOTIFY(LVN_GETINFOTIP, IDC_CONNECTION_LIST, &ConnectionListDialog::OnGetInfoTip)
    ON_NOTIFY(NM_CUSTOMDRAW, IDC_CONNECTION_LIST, &ConnectionListDialog::OnCustomDrawList)
    ON_BN_CLICKED(IDC_CONNECTION_NEW, &ConnectionListDialog::OnNewClicked)
    ON_BN_CLICKED(IDC_CONNECTION_EDIT, &ConnectionListDialog::OnEditClicked)
    ON_BN_CLICKED(IDC_CONNECTION_DELETE, &ConnectionListDialog::OnDeleteClicked)
    ON_BN_CLICKED(IDC_CONNECTION_CONNECT, &ConnectionListDialog::OnConnectClicked)
    ON_BN_CLICKED(IDC_CONNECTION_DUPLICATE, &ConnectionListDialog::OnDuplicateClicked)
    ON_NOTIFY(LVN_ITEMCHANGED, IDC_CONNECTION_LIST, &ConnectionListDialog::OnItemChanged)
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

    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());

    CListCtrl *list = static_cast<CListCtrl*>(GetDlgItem(IDC_CONNECTION_LIST));
    if (list) {
        // Flat: no sunken WS_EX_CLIENTEDGE; the outer border is
        // self-painted by ModernListCtrl (themed WS_BORDER vanished
        // on white).
        (m_listCtrl.SubclassWindow)(list->GetSafeHwnd());
        list->ModifyStyleEx(WS_EX_CLIENTEDGE, 0, SWP_FRAMECHANGED);
        list->ModifyStyle(LVS_SINGLESEL, 0);
        // No LVS_EX_DOUBLEBUFFER: with the Explorer theme and our
        // per-cell custom-draw repaint it dropped cells on one row
        // (CI screenshots showed a half-blank row); full-row custom
        // paint does not flicker noticeably without it.
        list->SetExtendedStyle(list->GetExtendedStyle()
            | LVS_EX_FULLROWSELECT
            | LVS_EX_HEADERINALLVIEWS
            | LVS_EX_INFOTIP);
        // Explorer theme for the scrollbar: with the theme stripped
        // (SetWindowTheme(L"", L"")) the list fell back to the classic
        // chunky scrollbar, at odds with the flat dialog. Selection
        // and row colors still come from custom draw below, which
        // repaints every cell, so the themed selection never shows.
        ::SetWindowTheme(list->GetSafeHwnd(), L"Explorer", nullptr);
        if (CToolTipCtrl *tips = list->GetToolTips())
            DialogStyle::styleTooltip(*tips);
        list->SetBkColor(Win10Theme::kSurface);
        list->SetTextBkColor(CLR_NONE);
        list->SetTextColor(Win10Theme::kText);
        // Taller rows via a placeholder small image list (the list view
        // sizes rows to it); no actual icons are shown.
        if (m_rowHeightImages.Create(Win10Theme::scale(8, dpi), Win10Theme::scale(kRowHeight, dpi),
                                     ILC_COLOR32, 1, 0)) {
            list->SetImageList(&m_rowHeightImages, LVSIL_SMALL);
        }
        if (CHeaderCtrl *header = list->GetHeaderCtrl()) {
            // Parenthesized: windowsx.h defines a SubclassWindow macro.
            (m_listHeader.SubclassWindow)(header->GetSafeHwnd());
            header->SetWindowPos(nullptr, 0, 0, 0, Win10Theme::scale(kHeaderHeight, dpi),
                                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        list->InsertColumn(kColumnName, L"Name", LVCFMT_LEFT, kDefaultColumnWidths[kColumnName]);
        list->InsertColumn(kColumnAddress, L"Address", LVCFMT_LEFT, kDefaultColumnWidths[kColumnAddress]);
        list->InsertColumn(kColumnUser, L"User", LVCFMT_LEFT, kDefaultColumnWidths[kColumnUser]);
        list->InsertColumn(kColumnDescription, L"Description", LVCFMT_LEFT, kDefaultColumnWidths[kColumnDescription]);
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

void ConnectionListDialog::OnItemDoubleClicked(NMHDR *notify, LRESULT *result)
{
    UNREFERENCED_PARAMETER(result);
    auto *nmItem = reinterpret_cast<NMITEMACTIVATE*>(notify);
    if (nmItem && nmItem->iItem >= 0)
        OnConnectClicked();
}

void ConnectionListDialog::OnItemRightClicked(NMHDR *notify, LRESULT *result)
{
    UNREFERENCED_PARAMETER(notify);
    *result = 0;

    auto *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return;

    // NM_RCLICK gives no coordinates; use the message cursor position.
    const DWORD cursorPos = GetMessagePos();
    const CPoint screenPoint(GET_X_LPARAM(cursorPos), GET_Y_LPARAM(cursorPos));
    CPoint clientPoint(screenPoint);
    list->ScreenToClient(&clientPoint);

    LVHITTESTINFO hit = {};
    hit.pt = clientPoint;
    const int item = ListView_HitTest(list->GetSafeHwnd(), &hit);
    if (item < 0)
        return;

    // Menu actions act on the current selection; move it to the row clicked.
    selectSingleRow(item);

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
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (list && list->GetItemCount() > 0)
        selectSingleRow(std::min(indices.front(), list->GetItemCount() - 1));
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

void ConnectionListDialog::OnItemChanged(NMHDR *notify, LRESULT *result)
{
    UNREFERENCED_PARAMETER(result);
    // Repaint rows whose focused state flipped so the current-row marker
    // (drawn in OnCustomDrawList) never lingers on the previous row.
    if (notify) {
        const auto *listView = reinterpret_cast<const NMLISTVIEW *>(notify);
        if (listView->iItem >= 0 && (listView->uChanged & LVIF_STATE)
            && ((listView->uOldState ^ listView->uNewState) & LVIS_FOCUSED)) {
            if (CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST))) {
                CRect itemRect;
                if (list->GetItemRect(listView->iItem, &itemRect, LVIR_BOUNDS))
                    list->InvalidateRect(itemRect, FALSE);
            }
        }
    }
    updateButtonStates();
}

void ConnectionListDialog::OnBeginDragList(NMHDR *notify, LRESULT *result)
{
    auto *drag = reinterpret_cast<NMLISTVIEW *>(notify);
    if (result)
        *result = 0;
    if (!drag || drag->iItem < 0)
        return;

    CPoint point;
    ::GetCursorPos(&point);
    beginListDrag(drag->iItem, point);
}

std::vector<std::wstring> ConnectionListDialog::selectedProfileNames() const
{
    return m_selectedProfileNames;
}

void ConnectionListDialog::refreshList(const std::vector<Profile> &profiles)
{
    CListCtrl *list = static_cast<CListCtrl*>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return;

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
    list->SetRedraw(FALSE);
    list->DeleteAllItems();

    for (int idx = 0; idx < static_cast<int>(m_currentProfiles.size()); ++idx) {
        const auto &p = m_currentProfiles[static_cast<std::size_t>(idx)];
        list->InsertItem(idx, p.name.c_str());
        // First enabled address (port only when non-default) plus a
        // (+N) count of further enabled fallbacks.
        list->SetItemText(idx, kColumnAddress, profileAddressSummary(p).c_str());
        list->SetItemText(idx, kColumnUser, p.username.c_str());
        list->SetItemText(idx, kColumnDescription, p.description.c_str());
        list->SetItemData(idx, static_cast<DWORD_PTR>(idx));
    }

    if (list->GetItemCount() > 0 && list->GetSelectedCount() == 0) {
        list->SetItemState(0,
                           LVIS_SELECTED | LVIS_FOCUSED,
                           LVIS_SELECTED | LVIS_FOCUSED);
        list->SetSelectionMark(0);
    }

    list->SetRedraw(TRUE);
    // Full repaint: with the Explorer theme + double buffering, a
    // row that was below the fold during the rebuild can otherwise
    // keep a stale half-painted cell (seen in CI screenshots).
    list->Invalidate(FALSE);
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
    CListCtrl *list = static_cast<CListCtrl*>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return {};

    POSITION pos = list->GetFirstSelectedItemPosition();
    if (!pos)
        return {};

    const int idx = list->GetNextSelectedItem(pos);
    if (idx < 0 || idx >= static_cast<int>(m_currentProfiles.size()))
        return {};

    return m_currentProfiles[idx];
}

void ConnectionListDialog::showNameConflictMessage(const CString &name)
{
    CString message;
    message.Format(L"Connection name \"%s\" already exists.", static_cast<LPCWSTR>(name));
    flatMessageBox(this, message, L"Duplicate Connection Name", MB_OK | MB_ICONWARNING);
}

std::vector<int> ConnectionListDialog::selectedIndices() const
{
    std::vector<int> indices;
    CListCtrl *list = static_cast<CListCtrl*>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return indices;

    POSITION pos = list->GetFirstSelectedItemPosition();
    while (pos) {
        const int idx = list->GetNextSelectedItem(pos);
        indices.push_back(idx);
    }
    return indices;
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

    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return;

    m_draggingList = true;
    m_dragSourceIndex = itemIndex;
    m_dragInsertIndex = itemIndex;
    m_dragImage = list->CreateDragImage(itemIndex, nullptr);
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
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list || !m_draggingList)
        return;

    m_dragInsertIndex = insertIndexForScreenPoint(screenPoint);
    if (m_dragImage)
        m_dragImage->DragMove(screenPoint);
    ::SetCursor(::LoadCursor(nullptr, IDC_SIZEALL));
    list->Invalidate(FALSE);

    LVINSERTMARK mark = {};
    if (list->GetItemCount() <= 0) {
        ListView_SetInsertMark(list->GetSafeHwnd(), &mark);
        return;
    }

    if (m_dragInsertIndex <= 0) {
        mark.iItem = 0;
        mark.dwFlags = 0;
    } else if (m_dragInsertIndex >= list->GetItemCount()) {
        mark.iItem = list->GetItemCount() - 1;
        mark.dwFlags = LVIM_AFTER;
    } else {
        mark.iItem = m_dragInsertIndex;
        mark.dwFlags = 0;
    }

    ListView_SetInsertMark(list->GetSafeHwnd(), &mark);
}

void ConnectionListDialog::endListDrag(bool commit)
{
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (list) {
        LVINSERTMARK clearMark = {};
        ListView_SetInsertMark(list->GetSafeHwnd(), &clearMark);
        list->Invalidate(FALSE);
    }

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

void ConnectionListDialog::OnCustomDrawList(NMHDR *notify, LRESULT *result)
{
    auto *customDraw = reinterpret_cast<NMLVCUSTOMDRAW *>(notify);
    if (!customDraw || !result)
        return;

    *result = CDRF_DODEFAULT;
    if (customDraw->nmcd.dwDrawStage == CDDS_PREPAINT) {
        *result = CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
        return;
    }

    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return;
    if (customDraw->nmcd.dwDrawStage == CDDS_POSTPAINT) {
        CDC *dc = CDC::FromHandle(customDraw->nmcd.hdc);
        if (!dc)
            return;
        if (list->GetItemCount() == 0) {
            // Empty-state hint in the blank area below the header.
            CRect clientRect;
            list->GetClientRect(&clientRect);
            if (CHeaderCtrl *header = list->GetHeaderCtrl()) {
                CRect headerRect;
                header->GetWindowRect(&headerRect);
                list->ScreenToClient(&headerRect);
                clientRect.top = headerRect.bottom;
            }
            CFont *oldFont = nullptr;
            if (CFont *font = list->GetFont())
                oldFont = dc->SelectObject(font);
            const int oldBkMode = dc->SetBkMode(TRANSPARENT);
            const COLORREF oldTextColor = dc->SetTextColor(Win10Theme::kTextDisabled);
            const bool searching = !m_searchText.IsEmpty();
            dc->DrawTextW(searching ? L"No connections match the search."
                                    : L"No connections yet \u2014 click New to add one.",
                          &clientRect,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            dc->SetTextColor(oldTextColor);
            dc->SetBkMode(oldBkMode);
            if (oldFont)
                dc->SelectObject(oldFont);
        }
        if (m_draggingList)
            drawDragInsertMarker(*dc, *list);
        return;
    }
    const int itemIndex = static_cast<int>(customDraw->nmcd.dwItemSpec);
    if (itemIndex < 0 || itemIndex >= list->GetItemCount())
        return;
    const UINT itemState = list->GetItemState(itemIndex, LVIS_SELECTED | LVIS_FOCUSED);
    const bool isSelected = (itemState & LVIS_SELECTED) != 0;
    // The current (focused) row gets a permanent marker, focus or not:
    // Space toggles selection from the search box, and without a visible
    // current row the toggle looks like it did nothing (the row was
    // pre-selected, so the first Space silently deselected it).
    const bool isCurrentRow = (itemState & LVIS_FOCUSED) != 0;
    const bool isDragSource = m_draggingList && itemIndex == m_dragSourceIndex;
    const COLORREF rowBackground =
        isSelected ? Win10Theme::kBrandAccentLight : Win10Theme::kSurface;

    if (customDraw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        // Draw the whole row ourselves and skip default painting:
        // with the Explorer theme (kept for its flat scrollbar) the
        // default hot-row painting erased most cells of the row
        // under the mouse, and unfocused selection painting fought
        // the row fill. One owner-drawn pass avoids both.
        CDC *dc = CDC::FromHandle(customDraw->nmcd.hdc);
        if (!dc)
            return;
        CRect itemRect;
        if (!list->GetItemRect(itemIndex, &itemRect, LVIR_BOUNDS))
            return;
        dc->FillSolidRect(itemRect, rowBackground);
        const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
        CFont *oldFont = nullptr;
        if (CFont *font = list->GetFont())
            oldFont = dc->SelectObject(font);
        const int oldBkMode = dc->SetBkMode(TRANSPARENT);
        // Cell rects from the column widths, not GetSubItemRect:
        // LVM_GETSUBITEMRECT with sub-item 0 returns the whole row's
        // bounds, so the Name label rect spanned every column and a
        // long name drew over the Address cell (DT_END_ELLIPSIS only
        // clips to the rect it is given). itemRect.left already
        // accounts for horizontal scrolling.
        int columnLeft = itemRect.left;
        for (int subItem = 0; subItem < kColumnCount; ++subItem) {
            const int columnWidth = list->GetColumnWidth(subItem);
            CRect cellRect(columnLeft, itemRect.top,
                           columnLeft + columnWidth, itemRect.bottom);
            columnLeft += columnWidth;
            CRect labelRect(cellRect);
            labelRect.left += Win10Theme::scale(8, dpi);
            labelRect.right -= Win10Theme::scale(4, dpi);
            if (subItem == kColumnName
                && itemIndex < static_cast<int>(m_currentProfiles.size())) {
                // Status dot before the name (no status column): green
                // connected, orange connecting, gray otherwise. The
                // exact state is the Name cell's tooltip.
                const ConnectionSessionPhase phase = connectionListPhaseForProfile(
                    m_currentProfiles[static_cast<std::size_t>(itemIndex)].name,
                    m_sessionStates);
                COLORREF dotColor = Win10Theme::kStatusDisconnected;
                if (phase == ConnectionSessionPhase::Connected)
                    dotColor = Win10Theme::kStatusConnected;
                else if (phase == ConnectionSessionPhase::Connecting)
                    dotColor = Win10Theme::kStatusConnecting;
                const int dotRadius = Win10Theme::scale(5, dpi);
                const int dotCx = cellRect.left + Win10Theme::scale(12, dpi);
                const int dotCy = cellRect.CenterPoint().y;
                // GDI Ellipse at ~10px lands on integer coordinates and
                // reads as a square with nubs, not a dot. Stamp a
                // supersampled circle blended over the row fill instead;
                // at this size that is cheaper than GDI+ startup.
                for (int y = dotCy - dotRadius; y < dotCy + dotRadius; ++y) {
                    for (int x = dotCx - dotRadius; x < dotCx + dotRadius; ++x) {
                        int coverage = 0;
                        for (int sy = 0; sy < 4; ++sy) {
                            for (int sx = 0; sx < 4; ++sx) {
                                const double dx = x + (sx + 0.5) / 4.0 - dotCx;
                                const double dy = y + (sy + 0.5) / 4.0 - dotCy;
                                if (dx * dx + dy * dy <= dotRadius * dotRadius)
                                    ++coverage;
                            }
                        }
                        if (coverage == 0)
                            continue;
                        const auto blend = [coverage](int fg, int bg) {
                            return (fg * coverage + bg * (16 - coverage)) / 16;
                        };
                        dc->FillSolidRect(x, y, 1, 1, RGB(
                            blend(GetRValue(dotColor), GetRValue(rowBackground)),
                            blend(GetGValue(dotColor), GetGValue(rowBackground)),
                            blend(GetBValue(dotColor), GetBValue(rowBackground))));
                    }
                }
                labelRect.left = dotCx + dotRadius + Win10Theme::scale(6, dpi);
                labelRect.right = cellRect.right - Win10Theme::scale(4, dpi);
            }
            const CString text = list->GetItemText(itemIndex, subItem);
            dc->SetTextColor(subItem == kColumnName
                ? Win10Theme::kText : Win10Theme::kTextSubtle);
            // Belt and braces: clip to the cell so no column's text
            // can ever paint into its neighbour, whatever rect a
            // future change hands DrawText.
            const int savedDc = dc->SaveDC();
            dc->IntersectClipRect(cellRect);
            dc->DrawTextW(text.GetString(), &labelRect,
                          DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            dc->RestoreDC(savedDc);
        }
        dc->SetBkMode(oldBkMode);
        if (oldFont)
            dc->SelectObject(oldFont);
        // Hairline row separator under every row.
        CPen separator(PS_SOLID, 1, Win10Theme::kBorderSubtle);
        CPen *oldPen = dc->SelectObject(&separator);
        dc->MoveTo(itemRect.left, itemRect.bottom - 1);
        dc->LineTo(itemRect.right, itemRect.bottom - 1);
        dc->SelectObject(oldPen);
        if (isDragSource) {
            CBrush frameBrush(Win10Theme::kBrandAccent);
            dc->FrameRect(itemRect, &frameBrush);
        } else if (isCurrentRow) {
            // Current-row marker without a four-sided border (the
            // selected row is just the light fill): a short brand
            // bar at the left edge, visible whether or not the row
            // is selected, so Space toggling still shows which row
            // it acts on.
            CRect bar(itemRect.left, itemRect.top,
                      itemRect.left + Win10Theme::scale(3, dpi),
                      itemRect.bottom);
            dc->FillSolidRect(bar, Win10Theme::kBrandAccent);
        }
        *result = CDRF_SKIPDEFAULT;
        return;
    }

}

int ConnectionListDialog::insertIndexForScreenPoint(CPoint screenPoint) const
{
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list || list->GetItemCount() <= 0)
        return 0;

    CPoint clientPoint(screenPoint);
    list->ScreenToClient(&clientPoint);

    LVHITTESTINFO hit = {};
    hit.pt = clientPoint;
    const int item = ListView_HitTest(list->GetSafeHwnd(), &hit);
    if (item < 0) {
        if (clientPoint.y < 0)
            return 0;
        return list->GetItemCount();
    }

    CRect itemRect;
    list->GetItemRect(item, &itemRect, LVIR_BOUNDS);
    const int topThreshold = itemRect.top + itemRect.Height() / 3;
    const int bottomThreshold = itemRect.bottom - itemRect.Height() / 3;

    if (m_dragSourceIndex >= 0) {
        if (item > m_dragSourceIndex)
            return clientPoint.y < topThreshold ? item : item + 1;
        if (item < m_dragSourceIndex)
            return clientPoint.y > bottomThreshold ? item + 1 : item;
    }

    return clientPoint.y < itemRect.CenterPoint().y ? item : item + 1;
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
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list || list->GetHeaderCtrl() == nullptr
        || list->GetHeaderCtrl()->GetItemCount() < kColumnCount)
        return;
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    const int available = listAvailableWidth(*list, dpi);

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
            list->SetColumnWidth(col, width);
            total += width;
        }
        if (total < available)
            list->SetColumnWidth(kColumnDescription,
                list->GetColumnWidth(kColumnDescription) + (available - total));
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
            list->SetColumnWidth(col, width);
            assigned += width;
        }
        list->SetColumnWidth(kColumnDescription, available - assigned);
    }
    m_columnsReady = true;
}

void ConnectionListDialog::fitLastColumnToWidth(bool scrollbarToggleOnly)
{
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return;
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    const int available = listAvailableWidth(*list, dpi);
    int total = 0;
    for (int col = 0; col < kColumnCount; ++col)
        total += list->GetColumnWidth(col);
    const int delta = available - total;
    if (delta == 0)
        return;
    // On refresh only absorb scrollbar-sized deltas; anything larger
    // is the user having dragged a column, which stands until the
    // dialog itself resizes.
    if (scrollbarToggleOnly
        && std::abs(delta) > ::GetSystemMetricsForDpi(SM_CXVSCROLL, dpi) + 2)
        return;
    const int descriptionWidth = list->GetColumnWidth(kColumnDescription) + delta;
    const int minimum = Win10Theme::scale(kMinimumDescriptionWidth, dpi);
    if (descriptionWidth >= minimum)
        list->SetColumnWidth(kColumnDescription, descriptionWidth);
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
        if (CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST))) {
            for (int col = 0; col < kColumnCount; ++col) {
                CString key;
                key.Format(L"ColV2_%d", col);
                app->WriteProfileInt(L"Connections", key, list->GetColumnWidth(col));
            }
        }
    }
    CDialogEx::OnDestroy();
}

void ConnectionListDialog::refreshStatusDots(const std::vector<ConnectionSessionState> &previous)
{
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return;

    const int count = std::min(list->GetItemCount(),
                               static_cast<int>(m_currentProfiles.size()));
    for (int i = 0; i < count; ++i) {
        const auto &name = m_currentProfiles[static_cast<std::size_t>(i)].name;
        if (connectionListPhaseForProfile(name, m_sessionStates)
            != connectionListPhaseForProfile(name, previous)) {
            CRect itemRect;
            if (list->GetItemRect(i, &itemRect, LVIR_BOUNDS))
                list->InvalidateRect(itemRect, FALSE);
        }
    }
    updateButtonStates();
}

void ConnectionListDialog::OnColumnClicked(NMHDR *notify, LRESULT *result)
{
    *result = 0;
    const auto *listView = reinterpret_cast<const NMLISTVIEW *>(notify);
    if (!listView || listView->iSubItem < 0 || listView->iSubItem >= kColumnCount)
        return;
    if (m_sortColumn == listView->iSubItem)
        m_sortAscending = !m_sortAscending;
    else {
        m_sortColumn = listView->iSubItem;
        m_sortAscending = true;
    }
    m_listHeader.setSortIndicator(m_sortColumn, m_sortAscending);
    const std::vector<std::wstring> selectedNames = visibleSelectedNames();
    if (m_repo)
        refreshList(m_repo->search(m_searchText.GetString()));
    selectProfilesByName(selectedNames);
}

void ConnectionListDialog::OnGetInfoTip(NMHDR *notify, LRESULT *result)
{
    *result = 0;
    auto *infoTip = reinterpret_cast<NMLVGETINFOTIPW *>(notify);
    if (!infoTip || !infoTip->pszText || infoTip->cchTextMax <= 0
        || infoTip->iItem < 0
        || infoTip->iItem >= static_cast<int>(m_currentProfiles.size()))
        return;
    const Profile &profile =
        m_currentProfiles[static_cast<std::size_t>(infoTip->iItem)];
    std::wstring tip;
    switch (infoTip->iSubItem) {
    case kColumnName: {
        // The dot's exact state.
        tip = connectionListStatusText(profile.name, m_sessionStates);
        if (tip.empty())
            tip = L"Disconnected";
        break;
    }
    case kColumnAddress:
        // Every address line in try order, disabled keeping '#'.
        for (const std::wstring &line : profileAddressLines(profile)) {
            if (!tip.empty())
                tip += L"\r\n";
            tip += line;
        }
        break;
    case kColumnUser:
        tip = profile.username;
        break;
    case kColumnDescription:
        tip = profile.description;
        break;
    default:
        break;
    }
    wcsncpy_s(infoTip->pszText, static_cast<std::size_t>(infoTip->cchTextMax),
              tip.c_str(), _TRUNCATE);
}

void ConnectionListDialog::selectProfilesByName(const std::vector<std::wstring> &names)
{
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return;

    const std::vector<int> rows = retainedSelectionRowsForProfiles(m_currentProfiles, names);
    if (rows.empty())
        return;

    for (int i = 0; i < list->GetItemCount(); ++i)
        list->SetItemState(i, 0, LVIS_SELECTED | LVIS_FOCUSED);

    for (int row : rows)
        list->SetItemState(row, LVIS_SELECTED, LVIS_SELECTED);
    list->SetItemState(rows.back(), LVIS_FOCUSED, LVIS_FOCUSED);
    list->SetSelectionMark(rows.back());
    list->EnsureVisible(rows.back(), FALSE);
    updateButtonStates();
}

void ConnectionListDialog::selectSingleRow(int row)
{
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list || row < 0 || row >= list->GetItemCount())
        return;

    for (int i = 0; i < list->GetItemCount(); ++i)
        list->SetItemState(i, 0, LVIS_SELECTED | LVIS_FOCUSED);

    list->SetItemState(row,
                       LVIS_SELECTED | LVIS_FOCUSED,
                       LVIS_SELECTED | LVIS_FOCUSED);
    list->SetSelectionMark(row);
    list->EnsureVisible(row, FALSE);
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

void ConnectionListDialog::drawDragInsertMarker(CDC &dc, CListCtrl &list) const
{
    if (m_dragInsertIndex < 0)
        return;

    CRect clientRect;
    list.GetClientRect(&clientRect);
    if (clientRect.IsRectEmpty())
        return;

    int y = clientRect.top + 2;
    const int itemCount = list.GetItemCount();
    if (itemCount > 0) {
        if (m_dragInsertIndex <= 0) {
            CRect itemRect;
            list.GetItemRect(0, &itemRect, LVIR_BOUNDS);
            y = itemRect.top + 1;
        } else if (m_dragInsertIndex >= itemCount) {
            CRect itemRect;
            list.GetItemRect(itemCount - 1, &itemRect, LVIR_BOUNDS);
            y = itemRect.bottom - 1;
        } else {
            CRect itemRect;
            list.GetItemRect(m_dragInsertIndex, &itemRect, LVIR_BOUNDS);
            y = itemRect.top;
        }
    }

    const COLORREF markerColor = Win10Theme::kBrandAccent;
    CBrush brush(markerColor);
    CRect lineRect(clientRect.left, y - 1, clientRect.right, y + 2);
    dc.FillRect(&lineRect, &brush);
}

int ConnectionListDialog::currentRowIndex(CListCtrl &list) const
{
    int currentIndex = list.GetNextItem(-1, LVNI_FOCUSED);
    if (currentIndex < 0)
        currentIndex = list.GetSelectionMark();
    if (currentIndex < 0) {
        POSITION pos = list.GetFirstSelectedItemPosition();
        if (pos)
            currentIndex = list.GetNextSelectedItem(pos);
    }
    return currentIndex;
}

void ConnectionListDialog::setCurrentRowOnly(CListCtrl &list, int row)
{
    // Focused state and selection mark move; LVIS_SELECTED is untouched,
    // so a Space-built multi-selection survives Ctrl+Up/Down.
    for (int i = 0; i < list.GetItemCount(); ++i)
        list.SetItemState(i, 0, LVIS_FOCUSED);
    list.SetItemState(row, LVIS_FOCUSED, LVIS_FOCUSED);
    list.SetSelectionMark(row);
    list.EnsureVisible(row, FALSE);
}

bool ConnectionListDialog::moveCurrentSelectionBy(int delta)
{
    if (delta == 0)
        return false;

    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list || list->GetItemCount() <= 0)
        return false;

    const std::optional<int> targetIndex = targetSelectionIndex(
        currentRowIndex(*list), static_cast<int>(m_currentProfiles.size()), delta);
    if (!targetIndex.has_value())
        return false;

    selectSingleRow(*targetIndex);
    return true;
}

void ConnectionListDialog::toggleCurrentRowSelection()
{
    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return;

    const int currentIndex = list->GetNextItem(-1, LVNI_FOCUSED);
    if (currentIndex < 0)
        return;

    const bool selected = (list->GetItemState(currentIndex, LVIS_SELECTED) & LVIS_SELECTED) != 0;
    // SetItemState sends LVN_ITEMCHANGED, which refreshes button states
    // via OnItemChanged; update explicitly as well so the state is right
    // even if the notification is coalesced.
    list->SetItemState(currentIndex, selected ? 0 : LVIS_SELECTED, LVIS_SELECTED);
    CRect itemRect;
    if (list->GetItemRect(currentIndex, &itemRect, LVIR_BOUNDS))
        list->InvalidateRect(itemRect, FALSE);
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

    CListCtrl *list = static_cast<CListCtrl *>(GetDlgItem(IDC_CONNECTION_LIST));
    if (!list)
        return true;

    const int itemCount = list->GetItemCount();
    const int currentRow = currentRowIndex(*list);
    const int pageSize = std::max(1, list->GetCountPerPage());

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
            setCurrentRowOnly(*list, targetRow);
        break;
    case ConnectionListKeyAction::ExtendSelection: {
        const auto result =
            extendConnectionListSelection(m_shiftSelection, currentRow, itemCount, targetRow);
        if (result.has_value()) {
            m_shiftSelection = result->state;
            for (int i = 0; i < itemCount; ++i)
                list->SetItemState(i, 0, LVIS_SELECTED);
            for (int row : result->selectedRows)
                list->SetItemState(row, LVIS_SELECTED, LVIS_SELECTED);
            setCurrentRowOnly(*list, result->targetRow);
            updateButtonStates();
        }
        break;
    }
    case ConnectionListKeyAction::SelectAllVisible:
        for (int i = 0; i < itemCount; ++i)
            list->SetItemState(i, LVIS_SELECTED, LVIS_SELECTED);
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
