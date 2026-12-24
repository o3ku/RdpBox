#include "PasswordEyeButton.h"

#include "Win10Theme.h"

IMPLEMENT_DYNAMIC(PasswordEyeButton, CButton)

BEGIN_MESSAGE_MAP(PasswordEyeButton, CButton)
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
END_MESSAGE_MAP()

PasswordEyeButton::PasswordEyeButton() = default;

PasswordEyeButton::~PasswordEyeButton() = default;

void PasswordEyeButton::setVisible(bool visible)
{
    if (m_visible == visible)
        return;
    m_visible = visible;
    if (GetSafeHwnd())
        Invalidate(FALSE);
}

void PasswordEyeButton::DrawItem(LPDRAWITEMSTRUCT drawItem)
{
    if (!drawItem || !drawItem->hDC)
        return;

    CDC dc;
    dc.Attach(drawItem->hDC);
    const CRect rect = drawItem->rcItem;
    const bool pressed = (drawItem->itemState & ODS_SELECTED) != 0;
    const bool focused = (drawItem->itemState & ODS_FOCUS) != 0;
    const bool disabled = (drawItem->itemState & ODS_DISABLED) != 0;

    // Borderless icon button: erase with the dialog background (the brush
    // the parent would paint behind a button) and draw only the eye.
    // Hover/pressed feedback is the icon colour, not a filled box.
    HBRUSH backgroundBrush = nullptr;
    if (CWnd *parent = GetParent()) {
        backgroundBrush = reinterpret_cast<HBRUSH>(
            parent->SendMessage(WM_CTLCOLORBTN, reinterpret_cast<WPARAM>(dc.GetSafeHdc()),
                                reinterpret_cast<LPARAM>(GetSafeHwnd())));
    }
    if (backgroundBrush)
        dc.FillRect(rect, CBrush::FromHandle(backgroundBrush));
    else
        dc.FillSolidRect(rect, ::GetSysColor(COLOR_BTNFACE));

    const COLORREF ink = disabled ? Win10Theme::kTextDisabled
        : pressed || m_hover || m_visible ? Win10Theme::kBrandAccentStrong
                                          : Win10Theme::kTextSubtle;
    CPen pen(PS_SOLID, 1, ink);
    CBrush irisBrush(ink);
    HGDIOBJ oldPen = dc.SelectObject(pen);
    HGDIOBJ oldBrush = dc.SelectObject(GetStockObject(NULL_BRUSH));

    const CPoint center = rect.CenterPoint();
    const int halfWidth = 8;
    const int halfHeight = 5;
    dc.Ellipse(center.x - halfWidth, center.y - halfHeight,
               center.x + halfWidth, center.y + halfHeight);
    dc.SelectObject(irisBrush);
    dc.Ellipse(center.x - 2, center.y - 2, center.x + 3, center.y + 3);
    if (m_visible) {
        dc.SelectObject(GetStockObject(NULL_BRUSH));
        dc.MoveTo(center.x - halfWidth, center.y + halfHeight + 2);
        dc.LineTo(center.x + halfWidth, center.y - halfHeight - 2);
    }

    dc.SelectObject(oldBrush);
    dc.SelectObject(oldPen);

    if (focused && !disabled) {
        // Keyboard focus indicator hugs the icon, not the whole control.
        const CRect focusRect(center.x - halfWidth - 2, center.y - halfHeight - 3,
                              center.x + halfWidth + 3, center.y + halfHeight + 4);
        dc.DrawFocusRect(focusRect);
    }
    dc.Detach();
}

void PasswordEyeButton::OnMouseMove(UINT flags, CPoint point)
{
    if (!m_trackingMouse) {
        TRACKMOUSEEVENT tme = {};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = GetSafeHwnd();
        m_trackingMouse = ::TrackMouseEvent(&tme) != FALSE;
        m_hover = true;
        Invalidate(FALSE);
    }
    CButton::OnMouseMove(flags, point);
}

void PasswordEyeButton::OnMouseLeave()
{
    m_trackingMouse = false;
    m_hover = false;
    Invalidate(FALSE);
    CButton::OnMouseLeave();
}
