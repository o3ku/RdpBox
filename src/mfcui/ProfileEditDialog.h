#pragma once

#include <afxwin.h>
#include <afxdialogex.h>

#include "common/profiles/Profile.h"
#include "mfcui/FlatButton.h"
#include "mfcui/PasswordEyeButton.h"

#include <string>
#include <vector>

constexpr UINT wmRustDeskTestDone = WM_APP + 1;

class ProfileEditDialog : public CDialogEx
{
    DECLARE_DYNAMIC(ProfileEditDialog)

public:
    explicit ProfileEditDialog(CWnd *parent = nullptr);
    virtual ~ProfileEditDialog();

    void setProfile(const Profile &profile);
    // Names already taken, for the in-dialog duplicate check.
    void setExistingNames(std::vector<std::wstring> names);
    Profile profile() const;

public:
    BOOL PreTranslateMessage(MSG *msg) override;

protected:
    virtual BOOL OnInitDialog();
    virtual void OnOK();
    virtual void DoDataExchange(CDataExchange *dx);

    DECLARE_MESSAGE_MAP()

private:
    afx_msg void OnRustDeskIdChanged();
    afx_msg void OnPasswordEyeClicked();
    afx_msg void OnRustDeskPasswordEyeClicked();
    void togglePasswordVisibility(UINT editId, PasswordEyeButton &eye);
    afx_msg void OnRustDeskTestClicked();
    afx_msg LRESULT OnRustDeskTestDone(WPARAM ok, LPARAM text);
    void updateRustDeskTestButton();
    bool readFields(Profile &profile, CString &error) const;

    Profile m_profile;
    std::vector<std::wstring> m_existingNames;
    WCHAR m_passwordChar = 0;
    CString m_name;
    CString m_addresses;
    CString m_username;
    CString m_password;
    CString m_rdId;
    CString m_rdPassword;

    FlatButton m_btnOK;
    FlatButton m_btnCancel;
    PasswordEyeButton m_passwordEye;
    PasswordEyeButton m_rdPasswordEye;
    CToolTipCtrl m_tooltip;
};
