#pragma once

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>

// Flat QMessageBox in the shared dialog style, matching the MFC
// FlatMessageDialog: white (dialog-color) background via QSS in
// QtMain.cpp, square 96x28 buttons, primary button rightmost, and a
// flat brand-orange disc glyph instead of the native blue question
// mark (amber for warning, red for critical, as in MFC).

inline QPixmap qtFlatMessageIcon(QMessageBox::Icon icon)
{
    QColor disc(0xcb, 0x83, 0x06); // brand orange
    QString glyph = QStringLiteral("?");
    switch (icon) {
    case QMessageBox::Warning:
        disc = QColor(0xa6, 0x68, 0x00);
        glyph = QStringLiteral("!");
        break;
    case QMessageBox::Critical:
        disc = QColor(0xb3, 0x26, 0x1e);
        glyph = QStringLiteral("\u00D7");
        break;
    case QMessageBox::Information:
        glyph = QStringLiteral("i");
        break;
    default:
        break;
    }
    QPixmap pixmap(32, 32);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(disc);
    painter.drawEllipse(0, 0, 32, 32);
    QFont font = painter.font();
    font.setPixelSize(19);
    font.setWeight(QFont::DemiBold);
    painter.setFont(font);
    painter.setPen(Qt::white);
    painter.drawText(pixmap.rect(), Qt::AlignCenter, glyph);
    return pixmap;
}

// Primary (Yes/Ok) rightmost, secondary (No/Cancel) to its left,
// regardless of the platform order QMessageBox picks.
inline void qtArrangeMessageButtons(QMessageBox &box)
{
    auto *buttonBox = box.findChild<QDialogButtonBox *>();
    if (!buttonBox)
        return;
    auto *layout = qobject_cast<QHBoxLayout *>(buttonBox->layout());
    if (!layout)
        return;
    QPushButton *primary = nullptr;
    QPushButton *secondary = nullptr;
    for (QAbstractButton *abstract : buttonBox->buttons()) {
        auto *button = qobject_cast<QPushButton *>(abstract);
        if (!button)
            continue;
        const QMessageBox::StandardButton standard = box.standardButton(button);
        if (standard == QMessageBox::Yes || standard == QMessageBox::Ok)
            primary = button;
        else if (standard == QMessageBox::No || standard == QMessageBox::Cancel)
            secondary = button;
    }
    if (!primary || !secondary)
        return;
    layout->removeWidget(primary);
    layout->removeWidget(secondary);
    layout->addWidget(secondary);
    layout->addWidget(primary);
}

inline QMessageBox::StandardButton qtFlatMessageBox(
    QWidget *parent, QMessageBox::Icon icon, const QString &title, const QString &text,
    QMessageBox::StandardButtons buttons = QMessageBox::Ok,
    QMessageBox::StandardButton defaultButton = QMessageBox::NoButton,
    bool staysOnTop = false)
{
    QMessageBox box(icon, title, text, buttons, parent);
    box.setIconPixmap(qtFlatMessageIcon(icon));
    if (defaultButton != QMessageBox::NoButton)
        box.setDefaultButton(defaultButton);
    qtArrangeMessageButtons(box);
    if (staysOnTop) {
        box.setWindowFlag(Qt::WindowStaysOnTopHint, true);
        box.show();
        box.raise();
        box.activateWindow();
    }
    return static_cast<QMessageBox::StandardButton>(box.exec());
}

inline QMessageBox::StandardButton qtFlatWarning(QWidget *parent, const QString &title,
                                                 const QString &text)
{
    return qtFlatMessageBox(parent, QMessageBox::Warning, title, text);
}

inline QMessageBox::StandardButton qtFlatInformation(QWidget *parent, const QString &title,
                                                     const QString &text)
{
    return qtFlatMessageBox(parent, QMessageBox::Information, title, text);
}

inline QMessageBox::StandardButton qtFlatQuestion(
    QWidget *parent, const QString &title, const QString &text,
    QMessageBox::StandardButtons buttons = QMessageBox::Yes | QMessageBox::No,
    QMessageBox::StandardButton defaultButton = QMessageBox::NoButton)
{
    return qtFlatMessageBox(parent, QMessageBox::Question, title, text, buttons, defaultButton);
}
