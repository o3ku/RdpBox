#include "qtui/QtProfileDialog.h"
#include "qtui/QtFlatMessageBox.h"

#include "common/profiles/AddressLineEdit.h"
#include "common/ui/ProfileEditBehavior.h"
#include "qtui/QtDialogButtons.h"

#include <QAction>
#include <QApplication>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QKeyEvent>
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
    m_usernameEdit = new QLineEdit(this);
    m_passwordEdit = new QLineEdit(this);
    m_passwordEdit->setEchoMode(QLineEdit::Password);
    addPasswordEye(m_passwordEdit);
    m_descriptionEdit = new QLineEdit(this);
    m_addressesEdit = new QPlainTextEdit(this);
    m_addressesEdit->setPlaceholderText(tr("host or host:port"));
    m_addressesEdit->setTabChangesFocus(true);
    m_addressesEdit->setFixedHeight(72);
    m_addressesEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_addressesEdit->installEventFilter(this);

    auto *addressesHint = new QLabel(
        tr("One per line, tried top to bottom. # disables a line; "
           "Ctrl+/ toggles, Ctrl+Up/Down reorders."), this);
    addressesHint->setObjectName(QStringLiteral("mutedLabel"));
    addressesHint->setWordWrap(true);

    // A grid, not a form layout: QFormLayout sizes the addresses row from
    // the plain-text edit's size hint and lets the fixed-height edit overlap
    // the hint row below it.
    // All properties flat in one grid, no group box.
    auto *grid = new QGridLayout;
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(1, 1);
    grid->addWidget(makeLabel(tr("Name"), this), 0, 0);
    grid->addWidget(m_nameEdit, 0, 1);
    grid->addWidget(makeLabel(tr("Username"), this), 1, 0);
    grid->addWidget(m_usernameEdit, 1, 1);
    grid->addWidget(makeLabel(tr("Password"), this), 2, 0);
    grid->addWidget(m_passwordEdit, 2, 1);
    grid->addWidget(makeLabel(tr("Addresses"), this, true), 3, 0);
    grid->addWidget(m_addressesEdit, 3, 1);
    grid->addWidget(addressesHint, 4, 1);
    grid->addWidget(makeLabel(tr("Description"), this), 5, 0);
    grid->addWidget(m_descriptionEdit, 5, 1);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    arrangeDialogButtonsPrimaryRight(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &QtProfileDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);
    layout->addLayout(grid);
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
    m_descriptionEdit->setText(QString::fromStdWString(profile.description));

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
    profile.description = m_descriptionEdit->text().trimmed().toStdWString();

    applyProfileAddressLines(profile, parsed);
    return profile;
}

void QtProfileDialog::accept()
{
    const ProfileAddressListParse parsed =
        parseProfileAddressLines(m_addressesEdit->toPlainText().toStdWString());

    // A malformed line leaves the address list empty, so report the line
    // itself before the "nothing to connect to" check below.
    if (parsed.badLine != 0) {
        qtFlatWarning(
            this, tr("Invalid Address"),
            tr("Line %1: \"%2\" is not a valid address. Use host or host:port.")
                .arg(parsed.badLine)
                .arg(QString::fromStdWString(parsed.badText)));
        return;
    }

    const Profile candidate = profileFrom(parsed);
    const ProfileEditValidationResult validation = validateProfileEditFields(
        candidate.name, !profileAddresses(candidate).empty(),
        m_existingNames, m_profile.name);

    if (validation == ProfileEditValidationResult::MissingRequiredField) {
        qtFlatWarning(this, tr("Connection Properties"),
                             candidate.name.empty()
                                 ? tr("Name is required.")
                                 : tr("Enter at least one enabled address."));
        return;
    }

    if (validation == ProfileEditValidationResult::InvalidNameCharacter) {
        qtFlatWarning(
            this,
            tr("Invalid Connection Name"),
            tr("Connection name cannot contain ',' or '\"'."));
        return;
    }

    if (validation == ProfileEditValidationResult::DuplicateName) {
        qtFlatWarning(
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

bool QtProfileDialog::eventFilter(QObject *watched, QEvent *event)
{
    // Addresses editor only: Ctrl+/ toggles the '#' disabled marker,
    // Ctrl+Up/Down moves whole lines. Scoped to this dialog's edit
    // control, so remote-session keys are never touched.
    if (watched == m_addressesEdit && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if ((key->modifiers() & Qt::ControlModifier) != 0
            && (key->key() == Qt::Key_Slash || key->key() == Qt::Key_Up
                || key->key() == Qt::Key_Down)) {
            QTextCursor cursor = m_addressesEdit->textCursor();
            const std::wstring text = m_addressesEdit->toPlainText().toStdWString();
            const AddressTextEdit edit = key->key() == Qt::Key_Slash
                ? toggleAddressLineComments(
                      text,
                      static_cast<std::size_t>(cursor.selectionStart()),
                      static_cast<std::size_t>(cursor.selectionEnd()))
                : moveAddressLines(
                      text,
                      static_cast<std::size_t>(cursor.selectionStart()),
                      static_cast<std::size_t>(cursor.selectionEnd()),
                      key->key() == Qt::Key_Up ? -1 : 1);
            if (edit.changed) {
                cursor.beginEditBlock();
                cursor.select(QTextCursor::Document);
                cursor.insertText(QString::fromStdWString(edit.text));
                cursor.setPosition(static_cast<int>(edit.selectionStart));
                cursor.setPosition(static_cast<int>(edit.selectionEnd),
                                   QTextCursor::KeepAnchor);
                cursor.endEditBlock();
                m_addressesEdit->setTextCursor(cursor);
            }
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}
