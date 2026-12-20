#pragma once

#include <afxwin.h>
#include <afxdialogex.h>

#include "common/profiles/Profile.h"
#include "mfcui/CardStatic.h"
#include "mfcui/FlatButton.h"

constexpr UINT wmRustDeskTestDone = WM_APP + 1;

class ProfileEditDialog : public CDialogEx
{
    DECLARE_DYNAMIC(ProfileEditDialog)

public:
    explicit ProfileEditDialog(CWnd *parent = nullptr);
    virtual ~ProfileEditDialog();

    void setProfile(const Profile &profile);
    Profile profile() const;

protected:
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    virtual void DoDataExchange(CDataExchange *dx);

    DECLARE_MESSAGE_MAP()

private:
    afx_msg void OnMoreClicked();
    afx_msg void OnRustDeskTestClicked();
    afx_msg LRESULT OnRustDeskTestDone(WPARAM ok, LPARAM text);
    void applyMoreExpanded(bool expanded);
    bool readAddressFields(Profile &p, CString &error) const;

    Profile m_profile;
    CString m_name;
    CString m_address;
    CString m_extra1;
    CString m_extra2;
    CString m_username;
    CString m_password;
    CString m_rdId;
    CString m_rdPassword;
    bool m_moreExpanded = false;

    FlatButton m_btnOK;
    FlatButton m_btnCancel;
    CardStatic m_cardRdp;
    CardStatic m_cardRustDesk;
};
