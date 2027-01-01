#pragma once

#include <afxwin.h>

// Search box with a magnifier glyph in the left margin and an accent
// underline while focused, matching the main window's flat style.
class SearchEdit : public CEdit
{
    DECLARE_DYNAMIC(SearchEdit)

public:
    SearchEdit();
    ~SearchEdit() override;

    // Reserve the icon margin; call once after subclassing.
    void applyIconMargin();

protected:
    afx_msg void OnPaint();
    afx_msg void OnNcPaint();
    afx_msg void OnSize(UINT type, int cx, int cy);
    afx_msg void OnSetFocus(CWnd *oldWindow);
    afx_msg void OnKillFocus(CWnd *newWindow);
    afx_msg void OnShowWindow(BOOL show, UINT status);
    afx_msg void OnMouseLeave();
    afx_msg BOOL OnEraseBkgnd(CDC *dc);
    afx_msg LRESULT OnRepaintFrame(WPARAM wParam, LPARAM lParam);

    DECLARE_MESSAGE_MAP()

private:
    void drawMagnifier(CDC &dc, const CRect &clientRect) const;
    // Vertically center the text rect so caret, typed text and the
    // placeholder share one baseline.
    void applyTextRect();
    CRect textRect() const;
};
