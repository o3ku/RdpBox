#pragma once

#include <afxwin.h>
#include <afxdialogex.h>

#include "common/profiles/Profile.h"
#include "mfcui/DialogStyle.h"
#include "mfcui/FlatButton.h"
#include "mfcui/PasswordEyeButton.h"

#include <string>
#include <vector>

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
    afx_msg HBRUSH OnCtlColor(CDC *dc, CWnd *window, UINT ctlColor);
    afx_msg void OnPasswordEyeClicked();
    void togglePasswordVisibility(UINT editId, PasswordEyeButton &eye);
    bool readFields(Profile &profile, CString &error) const;

    Profile m_profile;
    std::vector<std::wstring> m_existingNames;
    WCHAR m_passwordChar = 0;
    CString m_name;
    CString m_addresses;
    CString m_username;
    CString m_password;
    CString m_description;

    CBrush m_dialogBrush;
    FlatButton m_btnOK;
    FlatButton m_btnCancel;
    PasswordEyeButton m_passwordEye;
    DialogStyle::FlatEdit m_flatEdits[5];
    CToolTipCtrl m_tooltip;
};
