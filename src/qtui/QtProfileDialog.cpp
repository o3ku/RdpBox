#include "qtui/QtProfileDialog.h"

#include "common/ui/ProfileEditBehavior.h"

#include <QAction>
#include <QApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QVBoxLayout>

namespace
{
constexpr int kLabelWidth = 88;

QLabel *makeLabel(const QString &text, QWidget *parent, bool top = false)
{
    auto *label = new QLabel(text, parent);
    label->setFixedWidth(kLabelWidth);
    label->setAlignment(Qt::AlignRight | (top ? Qt::AlignTop : Qt::AlignVCenter));
    if (top)
        label->setContentsMargins(0, 6, 0, 0);
    return label;
}

QFormLayout *makeFormLayout()
{
    auto *form = new QFormLayout;
    form->setContentsMargins(12, 8, 12, 12);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(8);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return form;
}

// No eye asset ships with the app; paint one. The slash marks the visible
// state (click to hide again).
QIcon eyeIcon(bool visible)
{
    QPixmap pixmap(36, 36);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen(QColor(128, 128, 128), 3);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QRectF(3, 10, 30, 16));
    painter.setBrush(QColor(128, 128, 128));
    painter.drawEllipse(QRectF(14, 14, 8, 8));
    if (visible)
        painter.drawLine(QPointF(6, 30), QPointF(30, 6));
    return QIcon(pixmap);
}

void addPasswordEye(QLineEdit *edit)
{
    QAction *eye = edit->addAction(eyeIcon(false), QLineEdit::TrailingPosition);
    eye->setCheckable(true);
    eye->setToolTip(QObject::tr("Show password"));
    QObject::connect(eye, &QAction::toggled, edit, [edit, eye](bool visible) {
        edit->setEchoMode(visible ? QLineEdit::Normal : QLineEdit::Password);
        eye->setIcon(eyeIcon(visible));
        eye->setToolTip(visible ? QObject::tr("Hide password")
                                : QObject::tr("Show password"));
    });
}

}

QtProfileDialog::QtProfileDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Connection Properties"));
    setModal(true);

    m_nameEdit = new QLineEdit(this);

    auto *rdpGroup = new QGroupBox(tr("RDP"), this);
    m_usernameEdit = new QLineEdit(rdpGroup);
    m_passwordEdit = new QLineEdit(rdpGroup);
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    addPasswordEye(m_passwordEdit);
    m_addressesEdit = new QPlainTextEdit(rdpGroup);
    m_addressesEdit->setPlaceholderText(tr("host or host:port"));
    m_addressesEdit->setTabChangesFocus(true);
    m_addressesEdit->setFixedHeight(72);
    m_addressesEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto *addressesHint = new QLabel(
        tr("One per line, tried top to bottom."), rdpGroup);
    addressesHint->setObjectName(QStringLiteral("mutedLabel"));
    addressesHint->setWordWrap(true);

    // A grid, not a form layout: QFormLayout sizes the addresses row from
    // the plain-text edit's size hint and lets the fixed-height edit overlap
    // the hint row below it.
    auto *rdpGrid = new QGridLayout;
    rdpGrid->setContentsMargins(12, 8, 12, 12);
    rdpGrid->setHorizontalSpacing(8);
    rdpGrid->setVerticalSpacing(8);
    rdpGrid->setColumnStretch(1, 1);
    rdpGrid->addWidget(makeLabel(tr("Username"), rdpGroup), 0, 0);
    rdpGrid->addWidget(m_usernameEdit, 0, 1);
    rdpGrid->addWidget(makeLabel(tr("Password"), rdpGroup), 1, 0);
    rdpGrid->addWidget(m_passwordEdit, 1, 1);
    rdpGrid->addWidget(makeLabel(tr("Addresses"), rdpGroup, true), 2, 0);
    rdpGrid->addWidget(m_addressesEdit, 2, 1);
    rdpGrid->addWidget(addressesHint, 3, 1);
    rdpGroup->setLayout(rdpGrid);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QtProfileDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // The name row carries the group box's inner left/right margins so its
    // input lines up with the inputs inside the group.
    auto *nameForm = makeFormLayout();
    nameForm->setContentsMargins(15, 0, 15, 0);
    nameForm->addRow(makeLabel(tr("Name"), this), m_nameEdit);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);
    layout->addLayout(nameForm);
    layout->addWidget(rdpGroup);
    layout->addWidget(buttons);
    // The layout's minimum height compresses the fixed-height addresses
    // edit into the hint row; start at the full size hint instead.
    const QSize hint = sizeHint();
    resize(qMax(460, hint.width()), hint.height());
}

void QtProfileDialog::setExistingNames(std::vector<std::wstring> names)
{
    m_existingNames = std::move(names);
}

void QtProfileDialog::setProfile(const Profile &profile)
{
    m_profile = profile;
    m_nameEdit->setText(QString::fromStdWString(profile.name));
    m_usernameEdit->setText(QString::fromStdWString(profile.username));
    m_passwordEdit->setText(QString::fromStdWString(profile.password));

    QStringList addresses;
    for (const std::wstring &line : profileAddressLines(profile))
        addresses << QString::fromStdWString(line);
    m_addressesEdit->setPlainText(addresses.join(QLatin1Char('\n')));

}

Profile QtProfileDialog::profile() const
{
    return profileFrom(
        parseProfileAddressLines(m_addressesEdit->toPlainText().toStdWString()));
}

Profile QtProfileDialog::profileFrom(const ProfileAddressListParse &parsed) const
{
    Profile profile = m_profile;
    profile.name = m_nameEdit->text().trimmed().toStdWString();
    profile.username = m_usernameEdit->text().trimmed().toStdWString();
    profile.password = m_passwordEdit->text().toStdWString();
    // Domain is not edited; whatever the profile had stays in force.
    profile.clipboardEnabled = true;   // no longer a UI option: always on
    profile.ignoreCertificate = true;  // no longer a UI option: always on

    if (parsed.addresses.empty()) {
        profile.host.clear();
        profile.port = 3389;
        profile.extraAddresses.clear();
    } else {
        profile.host = parsed.addresses.front().host;
        profile.port = parsed.addresses.front().port;
        profile.extraAddresses.clear();
        for (std::size_t i = 1; i < parsed.addresses.size(); ++i) {
            profile.extraAddresses.push_back(
                formatProfileAddress(parsed.addresses[i].host, parsed.addresses[i].port));
        }
    }
    return profile;
}

void QtProfileDialog::accept()
{
    const ProfileAddressListParse parsed =
        parseProfileAddressLines(m_addressesEdit->toPlainText().toStdWString());

    // A malformed line leaves the address list empty, so report the line
    // itself before the "nothing to connect to" check below.
    if (parsed.badLine != 0) {
        QMessageBox::warning(
            this, tr("Invalid Address"),
            tr("Line %1: \"%2\" is not a valid address. Use host or host:port.")
                .arg(parsed.badLine)
                .arg(QString::fromStdWString(parsed.badText)));
        return;
    }

    const Profile candidate = profileFrom(parsed);
    const ProfileEditValidationResult validation = validateProfileEditFields(
        candidate.name, !candidate.host.empty(),
        m_existingNames, m_profile.name);

    if (validation == ProfileEditValidationResult::MissingRequiredField) {
        QMessageBox::warning(this, tr("Connection Properties"),
                             candidate.name.empty()
                                 ? tr("Name is required.")
                                 : tr("Enter at least one address."));
        return;
    }

    if (validation == ProfileEditValidationResult::InvalidNameCharacter) {
        QMessageBox::warning(
            this,
            tr("Invalid Connection Name"),
            tr("Connection name cannot contain ',' or '\"'."));
        return;
    }

    if (validation == ProfileEditValidationResult::DuplicateName) {
        QMessageBox::warning(
            this,
            tr("Duplicate Connection Name"),
            tr("A connection named \"%1\" already exists.")
                .arg(QString::fromStdWString(candidate.name)));
        m_nameEdit->setFocus();
        m_nameEdit->selectAll();
        return;
    }


    QDialog::accept();
}
