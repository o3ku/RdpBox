#pragma once

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QPushButton>

// Owner decision: the primary button is always rightmost, matching the MFC
// dialogs, instead of the platform order QDialogButtonBox picks (OK first
// on Windows). Both buttons also share one size, as in the MFC resources
// (66x18 DLU).
inline void arrangeDialogButtonsPrimaryRight(QDialogButtonBox *buttons)
{
    auto *ok = buttons->button(QDialogButtonBox::Ok);
    auto *cancel = buttons->button(QDialogButtonBox::Cancel);
    if (!ok || !cancel)
        return;
    for (QPushButton *button : {ok, cancel})
    {
        button->setMinimumWidth(96);
        button->setFixedHeight(28);
    }
    auto *layout = qobject_cast<QHBoxLayout *>(buttons->layout());
    if (!layout)
        return;
    layout->removeWidget(ok);
    layout->removeWidget(cancel);
    layout->addWidget(cancel);
    layout->addWidget(ok);
}
