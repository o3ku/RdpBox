#pragma once

#include "common/profiles/Profile.h"

#include <string>
#include <vector>

#include <QDialog>

class QLineEdit;
class QPlainTextEdit;

class QtProfileDialog : public QDialog
{
    Q_OBJECT

public:
    explicit QtProfileDialog(QWidget *parent = nullptr);

    void setProfile(const Profile &profile);
    // Names already taken, for the in-dialog duplicate check.
    void setExistingNames(std::vector<std::wstring> names);
    Profile profile() const;

protected:
    void accept() override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    Profile profileFrom(const ProfileAddressListParse &parsed) const;

    Profile m_profile;
    std::vector<std::wstring> m_existingNames;
    QLineEdit *m_nameEdit = nullptr;
    QLineEdit *m_usernameEdit = nullptr;
    QLineEdit *m_passwordEdit = nullptr;
    QLineEdit *m_descriptionEdit = nullptr;
    QPlainTextEdit *m_addressesEdit = nullptr;
};
