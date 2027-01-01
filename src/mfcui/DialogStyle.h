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

// Flat edit: drop the sunken themed edge, keep WS_BORDER's 1px hairline
// (same treatment as the Connections search box and list).
inline void flattenEdit(CWnd *edit)
{
    if (!edit || !edit->GetSafeHwnd())
        return;
    edit->ModifyStyleEx(WS_EX_CLIENTEDGE, 0, SWP_FRAMECHANGED);
    edit->ModifyStyle(0, WS_BORDER, SWP_FRAMECHANGED);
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
