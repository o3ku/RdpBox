#pragma once

#include <afxdialogex.h>

#include "mfcui/FlatButton.h"

// Flat replacement for the native MessageBox, in the shared dialog
// style (white background, 9pt Segoe UI, square FlatButtons 66x18
// DLU, primary button rightmost, system title bar). The native blue
// question-mark glyph becomes a flat brand-orange disc; warning and
// error keep their amber/red disc so severity still reads at a glance.
//
// `type` takes the usual MessageBox flags this app uses: MB_OK,
// MB_OKCANCEL, MB_YESNO, MB_ICONQUESTION/WARNING/ERROR/INFORMATION,
// MB_DEFBUTTON2, MB_TOPMOST, MB_SETFOREGROUND. Returns IDOK/IDCANCEL/
// IDYES/IDNO like MessageBox. Esc and the close box follow MessageBox
// semantics: OK -> IDOK, OK/Cancel -> IDCANCEL, Yes/No -> no close
// box and Esc does nothing (an explicit choice is required).
int flatMessageBox(CWnd *parent, const CString &text, const wchar_t *caption, UINT type);

class FlatMessageDialog : public CDialogEx
{
    DECLARE_DYNAMIC(FlatMessageDialog)

public:
    FlatMessageDialog(CWnd *parent, CString text, CString caption, UINT type);
    ~FlatMessageDialog() override;

protected:
    BOOL OnInitDialog() override;
    void DoDataExchange(CDataExchange *dx) override;
    BOOL PreTranslateMessage(MSG *msg) override;
    void OnOK() override;
    void OnCancel() override;

    DECLARE_MESSAGE_MAP()

    afx_msg HBRUSH OnCtlColor(CDC *dc, CWnd *wnd, UINT ctrlType);
    afx_msg void OnDrawItem(int id, LPDRAWITEMSTRUCT drawItem);
    afx_msg void OnButtonClicked(UINT id);

private:
    int primaryButtonId() const;
    int secondaryButtonId() const; // 0 when there is none
    int defaultButtonId() const;
    FlatButton *buttonForId(int id);

    CString m_text;
    CString m_caption;
    UINT m_type;
    CBrush m_dialogBrush;
    CFont m_iconFont;
    FlatButton m_btnYes;
    FlatButton m_btnNo;
    FlatButton m_btnOK;
    FlatButton m_btnCancel;
};
