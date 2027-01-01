#include "mfcui/FlatMessageDialog.h"

#include "mfcui/DialogStyle.h"
#include "mfcui/Win10Theme.h"
#include "resources/resource.h"

#include <algorithm>

IMPLEMENT_DYNAMIC(FlatMessageDialog, CDialogEx)

BEGIN_MESSAGE_MAP(FlatMessageDialog, CDialogEx)
    ON_WM_CTLCOLOR()
    ON_WM_DRAWITEM()
    ON_COMMAND_RANGE(IDOK, IDNO, &FlatMessageDialog::OnButtonClicked)
END_MESSAGE_MAP()

namespace
{
// Dialog geometry in DLU, matching the other dialogs (9 DLU margins,
// 66x18 buttons, 4 DLU gaps). Width adapts to the message within a
// clamp so short prompts stay compact and long errors wrap.
constexpr int kMargin = 9;
constexpr int kIconSize = 24;
constexpr int kIconTextGap = 10;
constexpr int kButtonWidth = 66;
constexpr int kButtonHeight = 18;
constexpr int kButtonGap = 4;
constexpr int kMinDialogWidth = 280;
constexpr int kMaxDialogWidth = 420;
constexpr int kTextTop = 12;
constexpr int kButtonsBottomMargin = 9;
constexpr int kTextButtonsGap = 14;

struct IconStyle
{
    COLORREF disc;
    const wchar_t *glyph;
};

IconStyle iconStyleFor(UINT type)
{
    switch (type & MB_ICONMASK) {
    case MB_ICONERROR:
        return { Win10Theme::kDanger, L"\u00D7" }; // multiplication x
    case MB_ICONWARNING:
        return { Win10Theme::kBrandAccentStrong, L"!" };
    case MB_ICONINFORMATION:
        return { Win10Theme::kBrandAccent, L"i" };
    case MB_ICONQUESTION:
    default:
        return { Win10Theme::kBrandAccent, L"?" };
    }
}
} // namespace

int flatMessageBox(CWnd *parent, const CString &text, const wchar_t *caption, UINT type)
{
    FlatMessageDialog dialog(parent, text, caption ? caption : L"", type);
    const INT_PTR result = dialog.DoModal();
    return result > 0 ? static_cast<int>(result) : IDCANCEL;
}

FlatMessageDialog::FlatMessageDialog(CWnd *parent, CString text, CString caption, UINT type)
    : CDialogEx(IDD_MESSAGE_DIALOG, parent)
    , m_text(std::move(text))
    , m_caption(std::move(caption))
    , m_type(type)
{
}

FlatMessageDialog::~FlatMessageDialog() = default;

int FlatMessageDialog::primaryButtonId() const
{
    return (m_type & MB_TYPEMASK) == MB_YESNO ? IDYES : IDOK;
}

int FlatMessageDialog::secondaryButtonId() const
{
    switch (m_type & MB_TYPEMASK) {
    case MB_YESNO:
        return IDNO;
    case MB_OKCANCEL:
        return IDCANCEL;
    default:
        return 0;
    }
}

int FlatMessageDialog::defaultButtonId() const
{
    const int secondary = secondaryButtonId();
    if (secondary != 0 && (m_type & MB_DEFMASK) == MB_DEFBUTTON2)
        return secondary;
    return primaryButtonId();
}

FlatButton *FlatMessageDialog::buttonForId(int id)
{
    switch (id) {
    case IDYES:
        return &m_btnYes;
    case IDNO:
        return &m_btnNo;
    case IDOK:
        return &m_btnOK;
    case IDCANCEL:
        return &m_btnCancel;
    default:
        return nullptr;
    }
}

void FlatMessageDialog::DoDataExchange(CDataExchange *dx)
{
    CDialogEx::DoDataExchange(dx);
    DDX_Control(dx, IDYES, m_btnYes);
    DDX_Control(dx, IDNO, m_btnNo);
    DDX_Control(dx, IDOK, m_btnOK);
    DDX_Control(dx, IDCANCEL, m_btnCancel);
}

BOOL FlatMessageDialog::OnInitDialog()
{
    CDialogEx::OnInitDialog();

    SetWindowText(m_caption);
    m_dialogBrush.CreateSolidBrush(Win10Theme::kSurface);

    // Yes/No has no dismiss path in a native MessageBox (close box
    // greyed, Esc inert); keep that so a choice is always explicit.
    if ((m_type & MB_TYPEMASK) == MB_YESNO) {
        if (CMenu *menu = GetSystemMenu(FALSE))
            menu->EnableMenuItem(SC_CLOSE, MF_BYCOMMAND | MF_GRAYED);
    }

    const int primary = primaryButtonId();
    const int secondary = secondaryButtonId();
    const int defaultId = defaultButtonId();
    for (int id : { IDYES, IDNO, IDOK, IDCANCEL }) {
        FlatButton *button = buttonForId(id);
        const bool shown = id == primary || id == secondary;
        button->ShowWindow(shown ? SW_SHOW : SW_HIDE);
        button->EnableWindow(shown);
        if (shown)
            DialogStyle::makeFlatOwnerDraw(*button, id == defaultId);
    }

    CWnd *text = GetDlgItem(IDC_MESSAGE_TEXT);
    text->SetWindowText(m_text);

    // Measure the wrapped message with the dialog font, then size the
    // dialog around it. MapDialogRect converts the DLU design values.
    auto dluToPx = [this](int dluX, int dluY) {
        CRect rect(0, 0, dluX, dluY);
        MapDialogRect(&rect);
        return CSize(rect.Width(), rect.Height());
    };

    CClientDC dc(this);
    CFont *oldFont = dc.SelectObject(GetFont());
    const int maxTextWidthPx =
        dluToPx(kMaxDialogWidth - 2 * kMargin - kIconSize - kIconTextGap, 0).cx;
    CRect measure(0, 0, maxTextWidthPx, 0);
    dc.DrawText(m_text, &measure, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    const int textWidthPx =
        std::max(static_cast<int>(measure.Width()), static_cast<int>(dluToPx(120, 0).cx));
    CRect wrapped(0, 0, textWidthPx, 0);
    dc.DrawText(m_text, &wrapped, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    const int textHeightPx = wrapped.Height();
    dc.SelectObject(oldFont);

    const int marginPx = dluToPx(kMargin, 0).cx;
    const int iconPx = dluToPx(kIconSize, kIconSize).cx;
    const int gapPx = dluToPx(kIconTextGap, 0).cx;
    const int textTopPx = dluToPx(0, kTextTop).cy;
    const int buttonWidthPx = dluToPx(kButtonWidth, 0).cx;
    const int buttonHeightPx = dluToPx(0, kButtonHeight).cy;
    const int buttonGapPx = dluToPx(kButtonGap, 0).cx;
    const int minWidthPx = dluToPx(kMinDialogWidth, 0).cx;

    const int contentWidthPx = marginPx + iconPx + gapPx + textWidthPx + marginPx;
    const int buttonsWidthPx = secondary != 0
        ? marginPx + 2 * buttonWidthPx + buttonGapPx + marginPx
        : marginPx + buttonWidthPx + marginPx;
    const int clientWidthPx = std::max({ contentWidthPx, buttonsWidthPx, minWidthPx });
    const int textBlockHeightPx = std::max(textHeightPx, iconPx);
    const int buttonsTopPx = textTopPx + textBlockHeightPx + dluToPx(0, kTextButtonsGap).cy;
    const int clientHeightPx = buttonsTopPx + buttonHeightPx + dluToPx(0, kButtonsBottomMargin).cy;

    CRect windowRect(0, 0, clientWidthPx, clientHeightPx);
    AdjustWindowRectEx(&windowRect, GetStyle(), FALSE, GetExStyle());
    SetWindowPos(nullptr, 0, 0, windowRect.Width(), windowRect.Height(),
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);

    if (CWnd *icon = GetDlgItem(IDC_MESSAGE_ICON))
        icon->MoveWindow(marginPx, textTopPx, iconPx, iconPx);
    text->MoveWindow(marginPx + iconPx + gapPx, textTopPx,
                     clientWidthPx - marginPx - iconPx - gapPx - marginPx, textHeightPx);

    // Primary rightmost, secondary to its left (shared dialog rule).
    const int primaryLeftPx = clientWidthPx - marginPx - buttonWidthPx;
    buttonForId(primary)->MoveWindow(primaryLeftPx, buttonsTopPx, buttonWidthPx, buttonHeightPx);
    if (secondary != 0) {
        buttonForId(secondary)->MoveWindow(primaryLeftPx - buttonGapPx - buttonWidthPx,
                                           buttonsTopPx, buttonWidthPx, buttonHeightPx);
    }

    // Center on the owner (the update prompts used a CBT hook for this
    // with the native box); a minimized owner centers on screen.
    CWnd *owner = GetParent();
    if (owner && owner->GetSafeHwnd() && !owner->IsIconic())
        CenterWindow(owner);
    else
        CenterWindow(nullptr);

    if (m_type & MB_TOPMOST)
        SetWindowPos(&CWnd::wndTopMost, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    if (m_type & MB_SETFOREGROUND)
        SetForegroundWindow();

    SendMessage(DM_SETDEFID, static_cast<WPARAM>(defaultId), 0);
    buttonForId(defaultId)->SetFocus();
    return FALSE; // focus set explicitly
}

BOOL FlatMessageDialog::PreTranslateMessage(MSG *msg)
{
    if (msg->message == WM_KEYDOWN && msg->wParam == VK_ESCAPE) {
        // MessageBox Esc semantics (see header).
        switch (m_type & MB_TYPEMASK) {
        case MB_OK:
            EndDialog(IDOK);
            return TRUE;
        case MB_OKCANCEL:
            EndDialog(IDCANCEL);
            return TRUE;
        default:
            return TRUE; // Yes/No: inert
        }
    }
    return CDialogEx::PreTranslateMessage(msg);
}

void FlatMessageDialog::OnOK()
{
    // Enter reaches here only via the default button command, which
    // OnButtonClicked handles; a stray IDOK from the dialog manager
    // means the primary action.
    EndDialog(primaryButtonId());
}

void FlatMessageDialog::OnCancel()
{
    // Close box / Alt+F4, same mapping as Esc.
    switch (m_type & MB_TYPEMASK) {
    case MB_OK:
        EndDialog(IDOK);
        break;
    case MB_OKCANCEL:
        EndDialog(IDCANCEL);
        break;
    default:
        break; // Yes/No: no dismiss path
    }
}

void FlatMessageDialog::OnButtonClicked(UINT id)
{
    EndDialog(static_cast<int>(id));
}

HBRUSH FlatMessageDialog::OnCtlColor(CDC *dc, CWnd *wnd, UINT ctrlType)
{
    HBRUSH brush = DialogStyle::ctlColor(dc, wnd, ctrlType, m_dialogBrush);
    return brush ? brush : CDialogEx::OnCtlColor(dc, wnd, ctrlType);
}

void FlatMessageDialog::OnDrawItem(int id, LPDRAWITEMSTRUCT drawItem)
{
    if (id != IDC_MESSAGE_ICON || !drawItem) {
        CDialogEx::OnDrawItem(id, drawItem);
        return;
    }
    CDC dc;
    dc.Attach(drawItem->hDC);
    const CRect rect = drawItem->rcItem;
    dc.FillSolidRect(rect, Win10Theme::kSurface);

    const IconStyle style = iconStyleFor(m_type);
    CBrush disc(style.disc);
    CPen edge(PS_SOLID, 1, style.disc);
    CBrush *oldBrush = dc.SelectObject(&disc);
    CPen *oldPen = dc.SelectObject(&edge);
    dc.Ellipse(rect);
    dc.SelectObject(oldBrush);
    dc.SelectObject(oldPen);

    if (!m_iconFont.GetSafeHandle()) {
        LOGFONTW lf = {};
        if (HFONT hFont = reinterpret_cast<HFONT>(GetFont()->GetSafeHandle()))
            GetObjectW(hFont, sizeof(lf), &lf);
        lf.lfHeight = -MulDiv(14, GetDeviceCaps(dc.GetSafeHdc(), LOGPIXELSY), 72);
        lf.lfWeight = FW_SEMIBOLD;
        m_iconFont.CreateFontIndirectW(&lf);
    }
    CFont *oldFont = dc.SelectObject(&m_iconFont);
    dc.SetBkMode(TRANSPARENT);
    dc.SetTextColor(Win10Theme::kSurface);
    dc.DrawText(style.glyph, CRect(rect), DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    dc.SelectObject(oldFont);
    dc.Detach();
}
