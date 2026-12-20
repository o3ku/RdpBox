#pragma once

#include <afxwin.h>
#include <afxdialogex.h>

#include "common/profiles/Profile.h"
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
    afx_msg void OnRustDeskIdChanged();
    afx_msg void OnRustDeskTestClicked();
    afx_msg LRESULT OnRustDeskTestDone(WPARAM ok, LPARAM text);
    void updateRustDeskTestButton();
    bool readFields(Profile &profile, CString &error) const;

    Profile m_profile;
    CString m_name;
    CString m_addresses;
    CString m_username;
    CString m_password;
    CString m_rdId;
    CString m_rdPassword;

    FlatButton m_btnOK;
    FlatButton m_btnCancel;
};
