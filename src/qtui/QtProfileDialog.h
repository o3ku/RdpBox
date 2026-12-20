#pragma once

#include "common/profiles/Profile.h"

#include <QDialog>
#include <QFrame>

class QCheckBox;
class QLabel;
class QLineEdit;
class QToolButton;
class QWidget;

class QtProfileDialog : public QDialog
{
    Q_OBJECT

public:
    explicit QtProfileDialog(QWidget *parent = nullptr);

    void setProfile(const Profile &profile);
    Profile profile() const;

protected:
    void accept() override;

private:
    void setMoreVisible(bool visible);
    void updateMoreHint();
    void runRustDeskTest();
    static QFrame *makeCard(const QString &caption, QWidget *parent);

    Profile m_profile;
    QLineEdit *m_nameEdit = nullptr;
    QLineEdit *m_addressEdit = nullptr;
    QToolButton *m_moreButton = nullptr;
    QWidget *m_extraRows = nullptr;
    QLabel *m_moreHint = nullptr;
    QLineEdit *m_extraEdits[2] = { nullptr, nullptr };
    QLineEdit *m_usernameEdit = nullptr;
    QLineEdit *m_passwordEdit = nullptr;
    QLineEdit *m_rustDeskIdEdit = nullptr;
    QLineEdit *m_rustDeskPasswordEdit = nullptr;
    QToolButton *m_rustDeskTestButton = nullptr;
};
