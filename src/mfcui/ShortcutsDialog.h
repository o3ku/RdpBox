#pragma once

#include <afxdialogex.h>

#include "common/ui/MainWindowShortcuts.h"
#include "mfcui/DialogStyle.h"
#include "mfcui/FlatButton.h"

// Registry-backed persistence for the configurable main-window shortcuts.
// Falls back to defaults for missing or invalid entries.
ui::MainWindowShortcutSettings loadMainWindowShortcutSettings();
void saveMainWindowShortcutSettings(const ui::MainWindowShortcutSettings &settings);

class ShortcutsDialog : public CDialogEx
{
    DECLARE_DYNAMIC(ShortcutsDialog)

public:
    explicit ShortcutsDialog(const ui::MainWindowShortcutSettings &settings, CWnd *parent = nullptr);

    ui::MainWindowShortcutSettings settings() const { return m_settings; }

protected:
    BOOL PreTranslateMessage(MSG *msg) override;
    BOOL OnInitDialog() override;
    void DoDataExchange(CDataExchange *dx) override;
    void OnOK() override;

    DECLARE_MESSAGE_MAP()

private:
    struct CaptureEdit
    {
        UINT controlId = 0;
        ui::ShortcutChord *chord = nullptr;
    };

    CaptureEdit *captureEditForFocus();
    void captureKey(UINT virtualKey);
    void refreshEditTexts();
    afx_msg HBRUSH OnCtlColor(CDC *dc, CWnd *window, UINT ctlColor);
    bool validateAndReport();

    CBrush m_dialogBrush;
    FlatButton m_btnOK;
    FlatButton m_btnCancel;
    ui::MainWindowShortcutSettings m_settings;
    CaptureEdit m_captures[3];
    DialogStyle::FlatEdit m_flatEdits[3];
};
