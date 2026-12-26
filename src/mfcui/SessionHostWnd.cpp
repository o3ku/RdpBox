#include "SessionHostWnd.h"

#include "common/ui/MainWindowShortcuts.h"
#include "ParentResizeForwarder.h"
#include "Win10Theme.h"

IMPLEMENT_DYNAMIC(SessionHostWnd, CWnd)

BEGIN_MESSAGE_MAP(SessionHostWnd, CWnd)
    ON_WM_ERASEBKGND()
    ON_WM_PAINT()
    ON_WM_LBUTTONDOWN()
END_MESSAGE_MAP()

SessionHostWnd::SessionHostWnd() = default;

SessionHostWnd::~SessionHostWnd() = default;

bool SessionHostWnd::create(CWnd *parent, const CRect &rect, UINT id)
{
    static HBRUSH s_brush = ::CreateSolidBrush(RGB(17, 17, 17));
    const CString className = AfxRegisterWndClass(CS_DBLCLKS,
                                                  ::LoadCursor(nullptr, IDC_ARROW),
                                                  s_brush,
                                                  nullptr);
    return CreateEx(0, className, L"SessionHost",
                    WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                    rect, parent, id) != FALSE;
}

BOOL SessionHostWnd::OnEraseBkgnd(CDC *dc)
{
    if (!dc)
        return FALSE;

    CRect rect;
    GetClientRect(&rect);
    dc->FillSolidRect(rect, RGB(17, 17, 17));
    return TRUE;
}

void SessionHostWnd::OnPaint()
{
    CPaintDC dc(this);
    CRect rect;
    GetClientRect(&rect);
    dc.FillSolidRect(rect, RGB(17, 17, 17));

    // Empty state: no visible session view covers the host. Session
    // views are child windows; when one is shown it paints over this.
    bool hasVisibleSession = false;
    for (CWnd *child = GetWindow(GW_CHILD); child;
         child = child->GetWindow(GW_HWNDNEXT)) {
        if (child->IsWindowVisible()) {
            hasVisibleSession = true;
            break;
        }
    }
    if (hasVisibleSession)
        return;

    const std::wstring hint = L"Press "
        + ui::shortcutChordText(ui::currentMainWindowShortcuts().openConnections)
        + L" to open Connections";
    HFONT font = Win10Theme::createUiFont(11);
    HGDIOBJ oldFont = font ? ::SelectObject(dc.GetSafeHdc(), font) : nullptr;
    dc.SetBkMode(TRANSPARENT);
    dc.SetTextColor(Win10Theme::kCaptionTextSubtle);
    dc.DrawTextW(hint.c_str(), &rect,
                 DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    if (oldFont)
        ::SelectObject(dc.GetSafeHdc(), oldFont);
    if (font)
        ::DeleteObject(font);
}

void SessionHostWnd::OnLButtonDown(UINT flags, CPoint point)
{
    CPoint screenPoint(point);
    ClientToScreen(&screenPoint);
    if (ParentResizeForwarder::forwardLButtonDown(this, screenPoint))
        return;

    CWnd::OnLButtonDown(flags, point);
}
