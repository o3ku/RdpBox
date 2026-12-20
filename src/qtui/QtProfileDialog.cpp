#include "qtui/QtProfileDialog.h"

#include "common/rdp/RustDeskTunnel.h"
#include "common/ui/ProfileEditBehavior.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QApplication>
#include <QThread>
#include <QRegularExpression>
#include <QStringList>

#include <memory>
#include <thread>
#include <QToolButton>
#include <QVBoxLayout>

namespace
{
QLineEdit *makeAddressEdit(QWidget *parent)
{
    auto *edit = new QLineEdit(parent);
    edit->setPlaceholderText(QObject::tr("host or host:port"));
    return edit;
}
}

QtProfileDialog::QtProfileDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Connection"));
    setModal(true);
    resize(440, 0);

    m_nameEdit = new QLineEdit(this);

    // RDP card
    auto *rdpCard = makeCard(tr("RDP"), this);
    m_usernameEdit = new QLineEdit(rdpCard);
    m_passwordEdit = new QLineEdit(rdpCard);
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    m_addressEdit = makeAddressEdit(rdpCard);
    m_moreButton = new QToolButton(rdpCard);
    m_moreButton->setText(tr("+ More..."));
    m_moreButton->setAutoRaise(true);
    m_moreButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_moreButton->setCursor(Qt::PointingHandCursor);
    connect(m_moreButton, &QToolButton::clicked, this, [this] {
        setMoreVisible(m_extraRows->isHidden());
    });

    auto *addressRow = new QHBoxLayout;
    addressRow->setContentsMargins(0, 0, 0, 0);
    addressRow->addWidget(m_addressEdit, 1);
    addressRow->addWidget(m_moreButton);

    m_moreHint = new QLabel(rdpCard);
    m_moreHint->setObjectName(QStringLiteral("muted"));
    m_extraRows = new QWidget(rdpCard);
    auto *extraLayout = new QVBoxLayout(m_extraRows);
    extraLayout->setContentsMargins(0, 0, 0, 0);
    extraLayout->setSpacing(4);
    for (QLineEdit *&edit : m_extraEdits) {
        edit = makeAddressEdit(m_extraRows);
        connect(edit, &QLineEdit::textChanged, this, &QtProfileDialog::updateMoreHint);
        extraLayout->addWidget(edit);
    }

    auto *rdpForm = new QFormLayout;
    rdpForm->setContentsMargins(0, 0, 0, 0);
    rdpForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    rdpForm->addRow(tr("Username"), m_usernameEdit);
    rdpForm->addRow(tr("Password"), m_passwordEdit);
    rdpForm->addRow(tr("Address"), addressRow);
    auto *rdpCardLayout = new QVBoxLayout(rdpCard);
    rdpCardLayout->setContentsMargins(14, 18, 14, 14);
    auto *rdpCaption = new QLabel(tr("RDP"), rdpCard);
    rdpCaption->setObjectName(QStringLiteral("caption"));
    rdpCardLayout->addWidget(rdpCaption);
    rdpCardLayout->addLayout(rdpForm);
    rdpCardLayout->addWidget(m_moreHint);
    rdpCardLayout->addWidget(m_extraRows);
    rdpCardLayout->addWidget(new QLabel(tr("Tried top to bottom; any failure moves on."), rdpCard));

    // RustDesk card
    auto *rustDeskCard = makeCard(tr("RustDesk"), this);
    m_rustDeskIdEdit = new QLineEdit(rustDeskCard);
    m_rustDeskIdEdit->setPlaceholderText(tr("Leave empty to disable"));
    m_rustDeskPasswordEdit = new QLineEdit(rustDeskCard);
    m_rustDeskPasswordEdit->setEchoMode(QLineEdit::Password);
    m_rustDeskTestButton = new QToolButton(rustDeskCard);
    m_rustDeskTestButton->setText(tr("Test tunnel"));
    m_rustDeskTestButton->setAutoRaise(true);
    m_rustDeskTestButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_rustDeskTestButton->setCursor(Qt::PointingHandCursor);
    connect(m_rustDeskTestButton, &QToolButton::clicked, this, &QtProfileDialog::runRustDeskTest);
    connect(m_rustDeskIdEdit, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_rustDeskTestButton->setEnabled(!text.trimmed().isEmpty());
    });
    m_rustDeskTestButton->setEnabled(false);

    auto *rustDeskForm = new QFormLayout;
    rustDeskForm->setContentsMargins(0, 0, 0, 0);
    rustDeskForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    rustDeskForm->addRow(tr("RustDesk ID"), m_rustDeskIdEdit);
    rustDeskForm->addRow(tr("Password"), m_rustDeskPasswordEdit);
    auto *rustDeskCardLayout = new QVBoxLayout(rustDeskCard);
    rustDeskCardLayout->setContentsMargins(14, 18, 14, 14);
    auto *rustDeskCaption = new QLabel(tr("RUSTDESK"), rustDeskCard);
    rustDeskCaption->setObjectName(QStringLiteral("caption"));
    rustDeskCardLayout->addWidget(rustDeskCaption);
    rustDeskCardLayout->addLayout(rustDeskForm);
    rustDeskCardLayout->addWidget(m_rustDeskTestButton);
    auto *rustDeskNote = new QLabel(tr("Optional fallback when every address fails."), rustDeskCard);
    rustDeskNote->setObjectName(QStringLiteral("muted"));
    rustDeskCardLayout->addWidget(rustDeskNote);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QtProfileDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    auto *nameForm = new QFormLayout;
    nameForm->addRow(tr("Name"), m_nameEdit);
    layout->addLayout(nameForm);
    layout->addWidget(rdpCard);
    layout->addWidget(rustDeskCard);
    layout->addWidget(buttons);

    setMoreVisible(false);
}

QFrame *QtProfileDialog::makeCard(const QString &caption, QWidget *parent)
{
    auto *card = new QFrame(parent);
    card->setObjectName(QStringLiteral("card"));
    card->setStyleSheet(QStringLiteral(
        "QFrame#card { background:#f5f6f8; border:none; border-radius:8px; }"
        "QFrame#card QLabel { background:transparent; }"
        "QLabel#muted { color:#8a8a8a; }"
        "QLabel#caption { color:#8a8a8a; font-size:11px; font-weight:600; }"));
    card->setProperty("caption", caption);
    return card;
}

void QtProfileDialog::setProfile(const Profile &profile)
{
    m_profile = profile;
    m_nameEdit->setText(QString::fromStdWString(profile.name));
    m_usernameEdit->setText(QString::fromStdWString(profile.username));
    m_passwordEdit->setText(QString::fromStdWString(profile.password));
    m_addressEdit->setText(QString::fromStdWString(formatProfileAddress(profile.host, profile.port)));
    for (int i = 0; i < 2; ++i)
        m_extraEdits[i]->setText(i < static_cast<int>(profile.extraAddresses.size())
                                     ? QString::fromStdWString(profile.extraAddresses[static_cast<std::size_t>(i)])
                                     : QString());
    m_rustDeskIdEdit->setText(QString::fromStdWString(profile.rustdeskId));
    m_rustDeskPasswordEdit->setText(QString::fromStdWString(profile.rustdeskPassword));
    setMoreVisible(!profile.extraAddresses.empty());
}

Profile QtProfileDialog::profile() const
{
    Profile profile = m_profile;
    profile.name = m_nameEdit->text().trimmed().toStdWString();
    const ProfileAddress first = parseProfileAddress(m_addressEdit->text().trimmed().toStdWString());
    profile.host = first.host;
    profile.port = first.port;
    // The dialog has room for two extras; a profile that carries more keeps
    // the rest, since those are not shown and so not edited here.
    std::vector<std::wstring> extras(m_profile.extraAddresses.begin() + std::min<std::size_t>(2, m_profile.extraAddresses.size()),
                                     m_profile.extraAddresses.end());
    profile.extraAddresses.clear();
    for (const QLineEdit *edit : m_extraEdits) {
        const QString text = edit->text().trimmed();
        if (text.isEmpty())
            continue;
        const ProfileAddress parsed = parseProfileAddress(text.toStdWString());
        if (!parsed.host.empty())
            profile.extraAddresses.push_back(formatProfileAddress(parsed.host, parsed.port));
    }
    profile.extraAddresses.insert(profile.extraAddresses.end(), extras.begin(), extras.end());
    profile.username = m_usernameEdit->text().trimmed().toStdWString();
    profile.password = m_passwordEdit->text().toStdWString();
    // Domain is not edited; whatever the profile had stays in force.
    profile.clipboardEnabled = true;   // no longer a UI option: always on
    profile.ignoreCertificate = true;  // no longer a UI option: always on
    profile.rustdeskId = m_rustDeskIdEdit->text().trimmed().toStdWString();
    profile.rustdeskPassword = m_rustDeskPasswordEdit->text().toStdWString();
    return profile;
}

void QtProfileDialog::setMoreVisible(bool visible)
{
    m_extraRows->setVisible(visible);
    m_moreButton->setText(visible ? tr("- Less...") : tr("+ More..."));
    updateMoreHint();
}

void QtProfileDialog::updateMoreHint()
{
    QStringList extras;
    for (const QLineEdit *edit : m_extraEdits) {
        const QString text = edit->text().trimmed();
        if (!text.isEmpty())
            extras << text;
    }
    const bool show = m_extraRows->isHidden() && !extras.isEmpty();
    m_moreHint->setText(tr("Also tries: %1").arg(extras.join(QStringLiteral(", "))));
    m_moreHint->setVisible(show);
}

void QtProfileDialog::runRustDeskTest()
{
    const std::wstring id = m_rustDeskIdEdit->text().trimmed().toStdWString();
    if (id.empty())
        return;
    m_rustDeskTestButton->setEnabled(false);
    m_rustDeskTestButton->setText(tr("Testing..."));

    // The handshake can take up to its 15 s timeout; keep the dialog responsive.
    const std::wstring password = m_rustDeskPasswordEdit->text().toStdWString();
    QPointer<QtProfileDialog> self(this);
    std::thread([self, id, password] {
        std::string error;
        int port = 0;
        {
            std::unique_ptr<rdp::RustDeskTunnel> tunnel = rdp::makeRustDeskTunnel();
            port = tunnel->open(rdp::RustDeskTunnelSpec{ id, password }, error);
            tunnel->close();
        }
        const QString text = port > 0
            ? tr("RustDesk tunnel OK.")
            : tr("RustDesk tunnel failed: %1").arg(QString::fromStdString(error));
        QMetaObject::invokeMethod(qApp, [self, text, ok = port > 0] {
            if (!self)
                return;
            self->m_rustDeskTestButton->setEnabled(true);
            self->m_rustDeskTestButton->setText(tr("Test tunnel"));
            if (ok)
                QMessageBox::information(self, tr("RustDesk Tunnel"), text);
            else
                QMessageBox::warning(self, tr("RustDesk Tunnel"), text);
        }, Qt::QueuedConnection);
    }).detach();
}

void QtProfileDialog::accept()
{
    const Profile candidate = profile();
    const ProfileEditValidationResult validation =
        validateProfileEditFields(candidate.name, m_addressEdit->text().trimmed().toStdWString());

    if (validation == ProfileEditValidationResult::MissingRequiredField) {
        QMessageBox::warning(this, tr("Connection"), tr("Name and address are required."));
        return;
    }

    if (validation == ProfileEditValidationResult::InvalidNameCharacter) {
        QMessageBox::warning(
            this,
            tr("Invalid Connection Name"),
            tr("Connection name cannot contain ',' or '\"'."));
        return;
    }

    if (candidate.host.empty()) {
        QMessageBox::warning(this, tr("Invalid Address"),
                             tr("\"%1\" is not a valid address. Use host or host:port.")
                                 .arg(m_addressEdit->text().trimmed()));
        return;
    }

    for (const QLineEdit *edit : m_extraEdits) {
        const QString text = edit->text().trimmed();
        if (!text.isEmpty() && parseProfileAddress(text.toStdWString()).host.empty()) {
            QMessageBox::warning(this, tr("Invalid Address"),
                                 tr("\"%1\" is not a valid address. Use host or host:port.").arg(text));
            return;
        }
    }

    if (!candidate.rustdeskId.empty()
        && !QString::fromStdWString(candidate.rustdeskId).trimmed().contains(QRegularExpression(QStringLiteral("^\\d{9}$")))) {
        QMessageBox::warning(this, tr("Invalid RustDesk ID"), tr("RustDesk ID must be 9 digits."));
        return;
    }

    QDialog::accept();
}
