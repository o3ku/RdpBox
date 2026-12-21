#pragma once

#include <afxwin.h>

// Owner-drawn eye toggle for a password edit. No eye asset ships with the
// app, so the glyph is painted: eye = click to show, eye with a slash =
// currently visible, click to hide.
class PasswordEyeButton : public CButton
{
    DECLARE_DYNAMIC(PasswordEyeButton)

public:
    PasswordEyeButton();
    ~PasswordEyeButton() override;

    void setVisible(bool visible);
    bool visible() const { return m_visible; }
    void DrawItem(LPDRAWITEMSTRUCT drawItem) override;

protected:
    afx_msg void OnMouseMove(UINT flags, CPoint point);
    afx_msg void OnMouseLeave();

    DECLARE_MESSAGE_MAP()

private:
    bool m_visible = false;
    bool m_hover = false;
    bool m_trackingMouse = false;
};
