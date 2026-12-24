#include "FlatButton.h"

#include "Win10Theme.h"

#include <uxtheme.h>

IMPLEMENT_DYNAMIC(FlatButton, CButton)

BEGIN_MESSAGE_MAP(FlatButton, CButton)
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
END_MESSAGE_MAP()

FlatButton::FlatButton() = default;

FlatButton::~FlatButton() = default;

void FlatButton::setDefault(bool isDefault)
{
    if (m_default == isDefault)
        return;
    m_default = isDefault;
    if (GetSafeHwnd())
        Invalidate(FALSE);
}

void FlatButton::setDanger(bool isDanger)
{
    if (m_danger == isDanger)
        return;
    m_danger = isDanger;
    if (GetSafeHwnd())
        Invalidate(FALSE);
}

void FlatButton::DrawItem(LPDRAWITEMSTRUCT drawItem)
{
    if (!drawItem)
        return;

    HDC originalDc = drawItem->hDC;
    if (!originalDc)
        return;

    CRect rect = drawItem->rcItem;

    HDC bufferedDc = nullptr;
    HPAINTBUFFER buffer = ::BeginBufferedPaint(originalDc, &rect, BPBF_TOPDOWNDIB,
                                               nullptr, &bufferedDc);
    HDC targetDc = bufferedDc ? bufferedDc : originalDc;

    CDC dc;
    dc.Attach(targetDc);

    const bool pressed = (drawItem->itemState & ODS_SELECTED) != 0;
    const bool focused = (drawItem->itemState & ODS_FOCUS) != 0;
    const bool disabled = (drawItem->itemState & ODS_DISABLED) != 0;

    COLORREF background;
    COLORREF textColor;
    COLORREF border;

    if (disabled) {
        background = Win10Theme::kSurfaceMuted;
        textColor = Win10Theme::kTextDisabled;
        border = Win10Theme::kBorderSubtle;
    } else if (m_default) {
        if (pressed || m_hover) {
            background = Win10Theme::kBrandAccentDark;
            border = Win10Theme::kBrandAccentDark;
        } else {
            background = Win10Theme::kBrandAccentStrong;
            border = Win10Theme::kBrandAccentStrong;
        }
        textColor = RGB(255, 255, 255);
    } else if (pressed) {
        background = m_danger ? Win10Theme::kDangerLight : Win10Theme::kBrandAccentPressed;
        textColor = m_danger ? Win10Theme::kDanger : Win10Theme::kText;
        border = m_danger ? Win10Theme::kDanger : Win10Theme::kBrandAccent;
    } else if (m_hover) {
        background = m_danger ? Win10Theme::kDangerLight : Win10Theme::kBrandAccentLight;
        textColor = m_danger ? Win10Theme::kDanger : Win10Theme::kText;
        border = m_danger ? Win10Theme::kDanger : Win10Theme::kBrandAccent;
    } else {
        background = Win10Theme::kSurface;
        textColor = m_danger ? Win10Theme::kDanger : Win10Theme::kText;
        border = Win10Theme::kBorder;
    }

    // Rounded corners: clear with the parent background first so the
    // corner cutouts match the dialog surface.
    if (CWnd *parent = GetParent()) {
        if (HBRUSH parentBrush = reinterpret_cast<HBRUSH>(
                parent->SendMessage(WM_CTLCOLORBTN,
                                    reinterpret_cast<WPARAM>(dc.GetSafeHdc()),
                                    reinterpret_cast<LPARAM>(GetSafeHwnd())))) {
            ::FillRect(dc.GetSafeHdc(), &rect, parentBrush);
        }
    }
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    const int radius = Win10Theme::scale(8, dpi);
    CPen borderPen(PS_SOLID, 1, border);
    CBrush fillBrush(background);
    CPen *oldPen = dc.SelectObject(&borderPen);
    CBrush *oldBrush = dc.SelectObject(&fillBrush);
    // GDI RoundRect excludes the right/bottom edge; inflate by one so
    // the border reaches the button bounds.
    CRect roundRect(rect);
    roundRect.right += 1;
    roundRect.bottom += 1;
    dc.RoundRect(roundRect, CPoint(radius, radius));
    dc.SelectObject(oldBrush);
    dc.SelectObject(oldPen);

    HFONT font = nullptr;
    if (CFont *inherited = GetFont())
        font = reinterpret_cast<HFONT>(inherited->GetSafeHandle());
    HGDIOBJ oldFont = font ? ::SelectObject(dc.GetSafeHdc(), font) : nullptr;

    CString text;
    GetWindowText(text);

    const int oldBkMode = dc.SetBkMode(TRANSPARENT);
    const COLORREF oldText = dc.SetTextColor(textColor);
    dc.DrawTextW(text, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    dc.SetTextColor(oldText);
    dc.SetBkMode(oldBkMode);

    if (oldFont)
        ::SelectObject(dc.GetSafeHdc(), oldFont);

    if (focused && !disabled) {
        CRect focusRect(rect);
        focusRect.DeflateRect(3, 3);
        dc.DrawFocusRect(focusRect);
    }

    dc.Detach();

    if (buffer) {
        ::BufferedPaintSetAlpha(buffer, &rect, 255);
        ::EndBufferedPaint(buffer, TRUE);
    }
}

void FlatButton::OnMouseMove(UINT flags, CPoint point)
{
    if (!m_trackingMouse) {
        TRACKMOUSEEVENT tme = {};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = GetSafeHwnd();
        ::TrackMouseEvent(&tme);
        m_trackingMouse = true;
    }

    if (!m_hover) {
        m_hover = true;
        Invalidate(FALSE);
    }

    CButton::OnMouseMove(flags, point);
}

void FlatButton::OnMouseLeave()
{
    m_trackingMouse = false;
    if (m_hover) {
        m_hover = false;
        Invalidate(FALSE);
    }
    CButton::OnMouseLeave();
}
