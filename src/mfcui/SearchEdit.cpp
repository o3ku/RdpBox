#include "SearchEdit.h"

#include "Win10Theme.h"

#include <algorithm>

IMPLEMENT_DYNAMIC(SearchEdit, CEdit)

namespace
{
// Posted frame repaint: runs after the dialog is visible and the
// initial themed NC paint has settled.
constexpr UINT kRepaintFrameMessage = WM_APP + 0x51;
}

BEGIN_MESSAGE_MAP(SearchEdit, CEdit)
    ON_WM_PAINT()
    ON_WM_NCPAINT()
    ON_WM_SIZE()
    ON_WM_SETFOCUS()
    ON_WM_KILLFOCUS()
    ON_WM_SHOWWINDOW()
    ON_WM_MOUSELEAVE()
    ON_WM_ERASEBKGND()
    ON_MESSAGE(kRepaintFrameMessage, &SearchEdit::OnRepaintFrame)
END_MESSAGE_MAP()

SearchEdit::SearchEdit() = default;

SearchEdit::~SearchEdit() = default;

void SearchEdit::applyIconMargin()
{
    if (!GetSafeHwnd())
        return;
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    SetMargins(Win10Theme::scale(26, dpi), Win10Theme::scale(6, dpi));
    applyTextRect();
}

CRect SearchEdit::textRect() const
{
    CRect clientRect;
    GetClientRect(&clientRect);
    int textHeight = clientRect.Height();
    if (CFont *font = GetFont()) {
        CClientDC dc(const_cast<SearchEdit *>(this));
        CFont *oldFont = dc.SelectObject(font);
        TEXTMETRICW metrics = {};
        if (dc.GetTextMetrics(&metrics))
            textHeight = metrics.tmHeight;
        dc.SelectObject(oldFont);
    }
    const int top = (clientRect.Height() - textHeight) / 2;
    return CRect(clientRect.left, top, clientRect.right, top + textHeight);
}

void SearchEdit::applyTextRect()
{
    if (!GetSafeHwnd())
        return;
    // The control is ES_MULTILINE in the resource (without
    // ES_WANTRETURN): single-line edits ignore EM_SETRECT's vertical
    // placement and top-align the caret above the placeholder
    // baseline. Centering the formatting rect on the font height
    // aligns caret, typed text and placeholder.
    CRect rect = textRect();
    // Multiline formatting rect replaces the margins: its left edge
    // is where the caret sits, so carry the icon margin here too.
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    rect.left += Win10Theme::scale(26, dpi);
    rect.right -= Win10Theme::scale(6, dpi);
    SendMessage(EM_SETRECT, 0, reinterpret_cast<LPARAM>(&rect));
}

void SearchEdit::OnSize(UINT type, int cx, int cy)
{
    CEdit::OnSize(type, cx, cy);
    applyTextRect();
}

void SearchEdit::OnPaint()
{
    // Let the edit paint its text first, then draw over the reserved
    // left margin (text never reaches it) and the focus line. The
    // placeholder is drawn here instead of using the native cue
    // banner: cue banner text ignores EM_SETMARGINS, so it starts at
    // the left edge and collides with the magnifier.
    Default();

    CClientDC dc(this);
    CRect clientRect;
    GetClientRect(&clientRect);
    drawMagnifier(dc, clientRect);

    if (GetWindowTextLength() == 0) {
        const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
        // Same vertical rect the caret/typed text use, so the
        // placeholder sits on their baseline. +6 past the input
        // margin so the caret does not strike through its first
        // letter.
        CRect textRect = this->textRect();
        textRect.left += Win10Theme::scale(32, dpi);
        textRect.right -= Win10Theme::scale(6, dpi);
        CFont *oldFont = dc.SelectObject(GetFont());
        const int oldBkMode = dc.SetBkMode(TRANSPARENT);
        const COLORREF oldText = dc.SetTextColor(Win10Theme::kTextDisabled);
        dc.DrawTextW(L"Search connections", &textRect,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        dc.SetTextColor(oldText);
        dc.SetBkMode(oldBkMode);
        dc.SelectObject(oldFont);
    }
    // A parent erase / themed paint must not leave the border
    // erased; repaint it after every client paint (the dialog
    // also sets WS_CLIPCHILDREN).
    OnNcPaint();
}

BOOL SearchEdit::OnEraseBkgnd(CDC *dc)
{
    const BOOL result = CEdit::OnEraseBkgnd(dc);
    OnNcPaint();
    return result;
}

void SearchEdit::OnMouseLeave()
{
    CEdit::OnMouseLeave();
    // Themed hover NC paint can land after a synchronous redraw.
    PostMessage(kRepaintFrameMessage);
}

void SearchEdit::OnNcPaint()
{
    // The themed edit border turns Windows-blue on focus; paint our own
    // neutral border instead (focus is shown by the orange underline).
    CWindowDC dc(this);
    CRect rect;
    GetWindowRect(&rect);
    rect.OffsetRect(-rect.left, -rect.top);
    // Flat 1px hairline. Focused: the bottom edge alone turns brand
    // orange (2px) instead of stacking an underline inside the gray
    // border, which read as a double line.
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    const int thickness = Win10Theme::scale(2, dpi);
    CRect underline(rect.left, rect.bottom - thickness,
                    rect.right, rect.bottom);
    if (GetFocus() == this) {
        dc.FillSolidRect(underline, Win10Theme::kBrandAccent);
    } else {
        // Erase the focused underline's inner row: the frame redraw
        // on kill-focus only repaints the 1px frame, so without this
        // the orange row above the bottom border stayed behind.
        dc.FillSolidRect(underline, Win10Theme::kSurface);
    }
    CBrush brush(Win10Theme::kControlBorder);
    dc.FrameRect(&rect, &brush);
    if (GetFocus() == this)
        dc.FillSolidRect(underline, Win10Theme::kBrandAccent);
}

void SearchEdit::drawMagnifier(CDC &dc, const CRect & /*clientRect*/) const
{
    const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
    const int cx = Win10Theme::scale(11, dpi);
    const int radius = Win10Theme::scale(4, dpi);
    const int handle = Win10Theme::scale(3, dpi);
    // Center the whole glyph (circle + handle bounding box) on the
    // text rect the caret/placeholder use, not the circle alone:
    // centering the circle left the handle hanging below the text.
    const int cy = textRect().CenterPoint().y - handle / 2;

    CPen pen(PS_SOLID, std::max(1, ::MulDiv(3, static_cast<int>(dpi), 192)),
             Win10Theme::kTextSubtle);
    CPen *oldPen = dc.SelectObject(&pen);
    CBrush *oldBrush = static_cast<CBrush *>(dc.SelectStockObject(NULL_BRUSH));
    dc.Ellipse(cx - radius, cy - radius, cx + radius, cy + radius);
    dc.MoveTo(cx + radius - 1, cy + radius - 1);
    dc.LineTo(cx + radius + handle, cy + radius + handle);
    dc.SelectObject(oldBrush);
    dc.SelectObject(oldPen);
}

void SearchEdit::OnSetFocus(CWnd *oldWindow)
{
    CEdit::OnSetFocus(oldWindow);
    RedrawWindow(nullptr, nullptr,
                 RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    PostMessage(kRepaintFrameMessage);
}

void SearchEdit::OnKillFocus(CWnd *newWindow)
{
    CEdit::OnKillFocus(newWindow);
    RedrawWindow(nullptr, nullptr,
                 RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
}

void SearchEdit::OnShowWindow(BOOL show, UINT status)
{
    CEdit::OnShowWindow(show, status);
    if (show) {
        // The dialog manager focuses this first control before the
        // dialog is visible, so the frame paint that ran then had no
        // focus underline and the set-focus redraw was swallowed.
        // The underline then only appeared on the first hover-driven
        // NC repaint and looked like a sticky hover effect. Repaint
        // the frame once visible so focus state is right from the
        // start.
        PostMessage(kRepaintFrameMessage);
    }
}

LRESULT SearchEdit::OnRepaintFrame(WPARAM /*wParam*/, LPARAM /*lParam*/)
{
    RedrawWindow(nullptr, nullptr,
                 RDW_INVALIDATE | RDW_FRAME | RDW_UPDATENOW);
    return 0;
}
