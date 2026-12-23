#include "SearchEdit.h"

#include "Win10Theme.h"

IMPLEMENT_DYNAMIC(SearchEdit, CEdit)

BEGIN_MESSAGE_MAP(SearchEdit, CEdit)
    ON_WM_PAINT()
    ON_WM_SETFOCUS()
    ON_WM_KILLFOCUS()
END_MESSAGE_MAP()

SearchEdit::SearchEdit() = default;

SearchEdit::~SearchEdit() = default;

void SearchEdit::applyIconMargin()
{
    if (!GetSafeHwnd())
        return;
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    SetMargins(Win10Theme::scale(26, dpi), Win10Theme::scale(6, dpi));
}

void SearchEdit::OnPaint()
{
    // Let the edit paint text/cue banner first, then draw over the
    // reserved left margin (text never reaches it) and the focus line.
    Default();

    CClientDC dc(this);
    CRect clientRect;
    GetClientRect(&clientRect);
    drawMagnifier(dc, clientRect);

    if (GetFocus() == this) {
        const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
        const int thickness = Win10Theme::scale(2, dpi);
        CRect underline(clientRect.left, clientRect.bottom - thickness,
                        clientRect.right, clientRect.bottom);
        dc.FillSolidRect(underline, Win10Theme::kAccent);
    }
}

void SearchEdit::drawMagnifier(CDC &dc, const CRect &clientRect) const
{
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    const int cx = Win10Theme::scale(13, dpi);
    const int cy = clientRect.CenterPoint().y;
    const int radius = Win10Theme::scale(5, dpi);

    CPen pen(PS_SOLID, Win10Theme::scale(2, dpi), Win10Theme::kTextSubtle);
    CPen *oldPen = dc.SelectObject(&pen);
    CBrush *oldBrush = static_cast<CBrush *>(dc.SelectStockObject(NULL_BRUSH));
    dc.Ellipse(cx - radius, cy - radius, cx + radius, cy + radius);
    const int handle = Win10Theme::scale(4, dpi);
    dc.MoveTo(cx + radius - 1, cy + radius - 1);
    dc.LineTo(cx + radius + handle, cy + radius + handle);
    dc.SelectObject(oldBrush);
    dc.SelectObject(oldPen);
}

void SearchEdit::OnSetFocus(CWnd *oldWindow)
{
    CEdit::OnSetFocus(oldWindow);
    Invalidate(FALSE);
}

void SearchEdit::OnKillFocus(CWnd *newWindow)
{
    CEdit::OnKillFocus(newWindow);
    Invalidate(FALSE);
}
