#pragma once

#include <afxcmn.h>
#include <afxdialogex.h>
#include <afxwin.h>

#include "common/profiles/Profile.h"
#include "common/ui/ConnectionListBehavior.h"
#include "mfcui/ConnectionsTableCtrl.h"
#include "mfcui/FlatButton.h"
#include "mfcui/SearchEdit.h"
#include "mfcui/Win10Theme.h"

#include <functional>
#include <string>
#include <vector>

class ProfileRepository;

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
    afx_msg void OnNewClicked();
    afx_msg void OnEditClicked();
    afx_msg void OnDeleteClicked();
    afx_msg void OnConnectClicked();
    afx_msg void OnDuplicateClicked();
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
    bool moveCurrentSelectionBy(int delta);
    void toggleCurrentRowSelection();
    int currentRowIndex() const;
    void setCurrentRowOnly(int row);
    void onTableColumnClicked(int column);
    std::wstring tableTooltipText(int row, int column) const;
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
    ConnectionsTableCtrl m_table;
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
