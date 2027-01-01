#pragma once

#include <afxcmn.h>
#include <afxdialogex.h>
#include <afxwin.h>

#include "common/profiles/Profile.h"
#include "common/ui/ConnectionListBehavior.h"
#include "mfcui/FlatButton.h"
#include "mfcui/SearchEdit.h"
#include "mfcui/Win10Theme.h"

#include <functional>
#include <string>
#include <vector>

class ProfileRepository;

// List header in the dialog's flat style: white, secondary-color text,
// hairline bottom border instead of the themed raised buttons.
class ModernListHeader : public CHeaderCtrl
{
public:
    // Column showing the sort triangle (-1: none) and its direction.
    void setSortIndicator(int column, bool ascending)
    {
        m_sortColumn = column;
        m_sortAscending = ascending;
        if (GetSafeHwnd())
            Invalidate(FALSE);
    }

protected:
    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC *dc);
    afx_msg LRESULT OnLayout(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    int m_sortColumn = -1;
    bool m_sortAscending = true;
};

// Connection list with a self-painted outer border: WS_BORDER's
// themed frame is nearly invisible on the white dialog (it only
// darkened on hover repaints), so paint the NC frame in
// kControlBorder like the edits. The list view's client area runs
// to the window's left/right/bottom edges (only the header and the
// scrollbar reserve space), so without reserved NC space the
// client background paints over the frame on those sides -- the
// left and bottom borders vanished below the header. Reserve 1px
// of NC area on those sides in WM_NCCALCSIZE so the frame sits
// outside the client area and cannot be overpainted.
class ModernListCtrl : public CListCtrl
{
protected:
    LRESULT WindowProc(UINT message, WPARAM wParam, LPARAM lParam) override
    {
        if (message == WM_NCCALCSIZE) {
            const LRESULT result =
                CListCtrl::WindowProc(message, wParam, lParam);
            const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
            const int border = Win10Theme::scale(1, dpi);
            RECT *client = wParam
                ? &reinterpret_cast<NCCALCSIZE_PARAMS *>(lParam)->rgrc[0]
                : reinterpret_cast<RECT *>(lParam);
            client->left += border;
            client->right -= border;
            client->bottom -= border;
            return result;
        }
        if (message == WM_NCPAINT) {
            CWindowDC dc(this);
            CRect rect;
            GetWindowRect(&rect);
            rect.OffsetRect(-rect.left, -rect.top);
            CBrush brush(Win10Theme::kControlBorder);
            dc.FrameRect(&rect, &brush);
            return 0;
        }
        const LRESULT result = CListCtrl::WindowProc(message, wParam, lParam);
        if (message == WM_SHOWWINDOW && wParam) {
            // Deferred past the initial themed NC paint, which can
            // otherwise land after us and paint over the border.
            PostMessage(kRepaintFrameMessage);
        } else if (message == kRepaintFrameMessage) {
            RedrawWindow(nullptr, nullptr,
                         RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
        }
        return result;
    }

private:
    static constexpr UINT kRepaintFrameMessage = WM_APP + 0x53;
};

class ConnectionListDialog : public CDialogEx
{
    DECLARE_DYNAMIC(ConnectionListDialog)

public:
    using SessionStatesProvider = std::function<std::vector<ConnectionSessionState>()>;
    // Fired after an edit saves, so an open session can take the new
    // snapshot (and follow a rename).
    using ProfileEditedCallback =
        std::function<void(const Profile &before, const Profile &profile)>;

    ConnectionListDialog(ProfileRepository *repo,
                         const SessionStatesProvider &statesProvider,
                         CWnd *parent = nullptr);
    virtual ~ConnectionListDialog();

    std::vector<std::wstring> selectedProfileNames() const;
    void setProfileEditedCallback(ProfileEditedCallback callback);
    BOOL PreTranslateMessage(MSG *msg) override;

protected:
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    virtual void OnCancel();
    virtual void OnClose();
    virtual void DoDataExchange(CDataExchange *dx);

    afx_msg void OnSearchChanged();
    afx_msg void OnItemDoubleClicked(NMHDR *notify, LRESULT *result);
    afx_msg void OnItemRightClicked(NMHDR *notify, LRESULT *result);
    afx_msg void OnNewClicked();
    afx_msg void OnEditClicked();
    afx_msg void OnDeleteClicked();
    afx_msg void OnConnectClicked();
    afx_msg void OnDuplicateClicked();
    afx_msg void OnItemChanged(NMHDR *notify, LRESULT *result);
    afx_msg void OnBeginDragList(NMHDR *notify, LRESULT *result);
    afx_msg void OnColumnClicked(NMHDR *notify, LRESULT *result);
    afx_msg void OnGetInfoTip(NMHDR *notify, LRESULT *result);
    afx_msg void OnCustomDrawList(NMHDR *notify, LRESULT *result);
    afx_msg void OnMouseMove(UINT flags, CPoint point);
    afx_msg void OnLButtonUp(UINT flags, CPoint point);
    afx_msg void OnTimer(UINT_PTR eventId);
    afx_msg void OnDestroy();
    afx_msg void OnSize(UINT type, int cx, int cy);
    afx_msg HBRUSH OnCtlColor(CDC *dc, CWnd *window, UINT ctlColor);

    DECLARE_MESSAGE_MAP()

private:
    std::vector<std::wstring> existingNames() const;
    void refreshList(const std::vector<Profile> &profiles);
    void updateButtonStates();
    Profile currentProfile() const;
    std::vector<int> selectedIndices() const;
    void showNameConflictMessage(const CString &name);
    void beginListDrag(int itemIndex, CPoint point);
    void updateListDrag(CPoint screenPoint);
    void endListDrag(bool commit);
    int insertIndexForScreenPoint(CPoint screenPoint) const;
    std::size_t repositoryTargetIndexForVisibleInsertIndex(int insertIndex) const;
    void selectProfilesByName(const std::vector<std::wstring> &names);
    void selectSingleRow(int row);
    void refreshStatusDots(const std::vector<ConnectionSessionState> &previous);
    void clearSearchFilter();
    bool searchHasText() const;
    bool isListFocused() const;
    bool isSearchFocused() const;
    std::vector<std::wstring> visibleSelectedNames() const;
    void drawDragInsertMarker(CDC &dc, CListCtrl &list) const;
    bool moveCurrentSelectionBy(int delta);
    void toggleCurrentRowSelection();
    int currentRowIndex(CListCtrl &list) const;
    void setCurrentRowOnly(CListCtrl &list, int row);
    bool handleListKey(ConnectionListKey key, bool controlDown, bool altDown, bool shiftDown);
    bool moveSelectedProfileBy(int delta);
    void applyInitialColumnWidths();
    void fitLastColumnToWidth(bool scrollbarToggleOnly);

    ProfileRepository *m_repo = nullptr;
    SessionStatesProvider m_statesProvider;
    ProfileEditedCallback m_profileEdited;
    std::vector<ConnectionSessionState> m_sessionStates;
    std::vector<std::wstring> m_connectedProfileNames;   // derived: connected subset
    std::vector<Profile> m_currentProfiles;
    std::vector<std::wstring> m_selectedProfileNames;
    CString m_searchText;

    SearchEdit m_searchEdit;
    ModernListHeader m_listHeader;
    ModernListCtrl m_listCtrl;
    CImageList m_rowHeightImages;
    CBrush m_dialogBrush;
    FlatButton m_btnNew;
    FlatButton m_btnEdit;
    FlatButton m_btnDuplicate;
    FlatButton m_btnDelete;
    FlatButton m_btnConnect;
    ConnectionListShiftSelection m_shiftSelection;
    bool m_columnsReady = false;
    int m_sortColumn = -1; // -1: repository (manual) order
    bool m_sortAscending = true;
    bool m_draggingList = false;
    int m_dragSourceIndex = -1;
    int m_dragInsertIndex = -1;
    CImageList *m_dragImage = nullptr;
};
