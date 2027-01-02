#pragma once

#include <afxwin.h>
#include <afxcmn.h>

#include "mfcui/FlatButton.h"
#include "mfcui/Win10Theme.h"

// Shared MFC dialog style, benchmarked on the Connections dialog:
// kSurface background, 9pt Segoe UI (set in the .rc), kText body
// text with kTextSubtle secondary text, white flat edits (1px hairline,
// no sunken WS_EX_CLIENTEDGE), square FlatButtons 18 DLU high and
// 66 DLU wide for OK/Cancel-class actions, 9 DLU outer margins and
// 4 DLU button gaps (geometry lives in mfc_ui.rc). Title bars stay the
// system frame on every dialog (owner decision 2026-12-29).
namespace DialogStyle
{

inline void makeFlatOwnerDraw(FlatButton &button, bool isDefault = false)
{
    if (button.GetSafeHwnd())
        button.ModifyStyle(BS_DEFPUSHBUTTON, BS_OWNERDRAW);
    button.setDefault(isDefault);
}

// Edit control with a self-painted flat border. WS_BORDER alone lets
// the visual style draw the frame: on the white dialog that themed
// hairline is nearly invisible until a hover repaint darkens it.
// Painting the NC frame ourselves (kControlBorder, brand-orange
// bottom edge on focus, same as the Connections search box) keeps
// the border plainly visible in every state.
class FlatEdit : public CEdit
{
protected:
    LRESULT WindowProc(UINT message, WPARAM wParam, LPARAM lParam) override
    {
        if (message == WM_NCPAINT) {
            paintFrame();
            return 0;
        }
        const LRESULT result = CEdit::WindowProc(message, wParam, lParam);
        if (message == WM_PAINT || message == WM_ERASEBKGND) {
            // Same defence as the Connections table border: a parent erase or a
            // themed client paint must not leave the border erased
            // (the dialogs also set WS_CLIPCHILDREN, see below).
            paintFrame();
        } else if (message == WM_SETFOCUS || message == WM_KILLFOCUS
                   || message == WM_MOUSELEAVE
                   || (message == WM_SHOWWINDOW && wParam)) {
            // Deferred: themed hover/focus NC paint can land after a
            // synchronous frame redraw and paint over our border.
            PostMessage(kRepaintFrameMessage);
        } else if (message == kRepaintFrameMessage) {
            paintFrame();
        }
        return result;
    }

private:
    void paintFrame()
    {
        if (!GetSafeHwnd() || !IsWindowVisible())
            return;
        CWindowDC dc(this);
        CRect rect;
        GetWindowRect(&rect);
        rect.OffsetRect(-rect.left, -rect.top);
        const UINT dpi = Win10Theme::dpiForWindow(GetSafeHwnd());
        const int thickness = Win10Theme::scale(2, dpi);
        CRect underline(rect.left, rect.bottom - thickness,
                        rect.right, rect.bottom);
        if (GetFocus() != this) {
            // Erase the focused underline's inner row, which the
            // 1px frame redraw alone leaves behind on kill-focus.
            dc.FillSolidRect(underline, Win10Theme::kSurface);
        }
        CBrush brush(Win10Theme::kControlBorder);
        dc.FrameRect(&rect, &brush);
        if (GetFocus() == this)
            dc.FillSolidRect(underline, Win10Theme::kBrandAccent);
    }

    static constexpr UINT kRepaintFrameMessage = WM_APP + 0x52;
};

// The self-painted control borders sit in NC rings inside the
// dialog's client area. Without WS_CLIPCHILDREN a parent
// background erase white-fills over those rings and no child
// repaint follows (the Connections list lost its left/bottom
// border after filter hover this way). Clip parent painting to
// exclude child windows on every dialog with flat controls.
inline void clipChildren(CWnd *dialog)
{
    if (dialog && dialog->GetSafeHwnd())
        dialog->ModifyStyle(0, WS_CLIPCHILDREN);
}

// Flat edit: drop the sunken themed edge and subclass for the
// self-painted border above. `flatEdit` must outlive the dialog.
inline void flattenEdit(CWnd *edit, FlatEdit &flatEdit)
{
    if (!edit || !edit->GetSafeHwnd())
        return;
    edit->ModifyStyleEx(WS_EX_CLIENTEDGE, 0, SWP_FRAMECHANGED);
    edit->ModifyStyle(0, WS_BORDER, SWP_FRAMECHANGED);
    (flatEdit.SubclassWindow)(edit->GetSafeHwnd());
}

inline bool isEditControl(CWnd *window)
{
    if (!window || !window->GetSafeHwnd())
        return false;
    wchar_t className[16] = {};
    ::GetClassNameW(window->GetSafeHwnd(), className, 16);
    return ::lstrcmpiW(className, L"Edit") == 0;
}

// WM_CTLCOLOR handling shared by the dialogs. `brush` is the dialog's
// own kSurface brush (created in OnInitDialog). Returns nullptr
// for control types the caller/default should handle. Read-only edits
// arrive as CTLCOLOR_STATIC, so edits are matched by class, not type.
inline HBRUSH ctlColor(CDC *dc, CWnd *window, UINT ctlColor, CBrush &brush)
{
    if (isEditControl(window)) {
        dc->SetBkColor(Win10Theme::kSurface);
        dc->SetTextColor(Win10Theme::kText);
        return static_cast<HBRUSH>(::GetStockObject(WHITE_BRUSH));
    }
    if (ctlColor == CTLCOLOR_DLG || ctlColor == CTLCOLOR_BTN
        || ctlColor == CTLCOLOR_STATIC) {
        dc->SetBkColor(Win10Theme::kSurface);
        dc->SetTextColor(Win10Theme::kText);
        if (brush.GetSafeHandle())
            return static_cast<HBRUSH>(brush.GetSafeHandle());
    }
    return nullptr;
}

// Tooltips in the dialog style: white, kText, 9pt Segoe UI instead of
// the native pale-yellow system tip. The font is process-lifetime.
inline void styleTooltip(CToolTipCtrl &tooltip)
{
    if (!tooltip.GetSafeHwnd())
        return;
    tooltip.SetTipBkColor(Win10Theme::kSurface);
    tooltip.SetTipTextColor(Win10Theme::kText);
    static HFONT font = Win10Theme::createUiFont(9);
    if (font)
        tooltip.SetFont(CFont::FromHandle(font));
}

} // namespace DialogStyle
