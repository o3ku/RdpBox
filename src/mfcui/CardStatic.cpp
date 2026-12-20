#include "CardStatic.h"

IMPLEMENT_DYNAMIC(CardStatic, CStatic)

void CardStatic::setCaption(const CString &caption)
{
    m_caption = caption;
    if (GetSafeHwnd())
        Invalidate(FALSE);
}

void CardStatic::DrawItem(LPDRAWITEMSTRUCT drawItem)
{
    if (!drawItem || !drawItem->hDC)
        return;

    CDC dc;
    dc.Attach(drawItem->hDC);
    CRect rect = drawItem->rcItem;

    // Panel: light grey, rounded, no border. Drawn with GDI so no GDI+ startup is needed.
    CRgn region;
    region.CreateRoundRectRgn(rect.left, rect.top, rect.right + 1, rect.bottom + 1, 12, 12);
    CBrush brush(RGB(245, 246, 248));
    dc.FillRgn(&region, &brush);

    if (!m_caption.IsEmpty()) {
        dc.SetBkMode(TRANSPARENT);
        CFont *oldFont = dc.SelectObject(GetFont());
        if (oldFont) {
            dc.SetTextColor(RGB(138, 138, 138));
            CRect textRect(rect.left + 12, rect.top + 6, rect.right - 12, rect.top + 22);
            CString upper = m_caption;
            upper.MakeUpper();
            dc.DrawText(upper, &textRect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
            dc.SelectObject(oldFont);
        }
    }
    dc.Detach();
}
