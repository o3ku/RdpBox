#include "ConnectionsTableCtrl.h"

#include "common/ui/ConnectionsTableGeometry.h"
#include "DialogStyle.h"
#include "Win10Theme.h"

#include <windowsx.h>

#include <algorithm>
#include <cwctype>

namespace
{
constexpr int kHeaderHeight = 28; // at 96 dpi
constexpr int kRowHeight = 25;    // at 96 dpi
constexpr int kMinimumColumnWidth = 24;
}

BEGIN_MESSAGE_MAP(ConnectionsTableCtrl, CWnd)
    ON_WM_PAINT()
    ON_WM_ERASEBKGND()
    ON_WM_SIZE()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONUP()
    ON_WM_LBUTTONDBLCLK()
    ON_WM_RBUTTONDOWN()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_SETCURSOR()
    ON_WM_MOUSEWHEEL()
    ON_WM_MOUSEHWHEEL()
    ON_WM_VSCROLL()
    ON_WM_HSCROLL()
    ON_WM_CHAR()
    ON_WM_GETDLGCODE()
    ON_WM_CAPTURECHANGED()
    ON_WM_DESTROY()
END_MESSAGE_MAP()

void ConnectionsTableCtrl::PreSubclassWindow()
{
    CWnd::PreSubclassWindow();
    // Native tooltip window (styled like the dialogs'); the text
    // follows the hovered cell via UpdateTipText in OnMouseMove.
    if (m_tooltip.Create(this, TTS_ALWAYSTIP | TTS_NOPREFIX)) {
        DialogStyle::styleTooltip(m_tooltip);
        m_tooltip.SetMaxTipWidth(400);
        m_tooltip.AddTool(this, L"");
        m_tooltip.Activate(TRUE);
    }
    updateScrollBars();
}

BOOL ConnectionsTableCtrl::PreTranslateMessage(MSG *msg)
{
    if (m_tooltip.GetSafeHwnd())
        m_tooltip.RelayEvent(msg);
    return CWnd::PreTranslateMessage(msg);
}

UINT ConnectionsTableCtrl::dpi() const
{
    return Win10Theme::dpiForWindow(GetSafeHwnd());
}

int ConnectionsTableCtrl::borderThickness() const
{
    return std::max(1, Win10Theme::scale(1, dpi()));
}

int ConnectionsTableCtrl::headerHeight() const
{
    return Win10Theme::scale(kHeaderHeight, dpi());
}

int ConnectionsTableCtrl::rowHeight() const
{
    return Win10Theme::scale(kRowHeight, dpi());
}

CRect ConnectionsTableCtrl::contentRect() const
{
    CRect client;
    GetClientRect(&client);
    const int border = borderThickness();
    client.DeflateRect(border, border);
    return client;
}

int ConnectionsTableCtrl::rowsTop() const
{
    return borderThickness() + headerHeight();
}

int ConnectionsTableCtrl::rowsViewportHeight() const
{
    return std::max(0, static_cast<int>(contentRect().Height()) - headerHeight());
}

int ConnectionsTableCtrl::columnsViewportWidth() const
{
    return std::max(0, static_cast<int>(contentRect().Width()));
}

std::vector<int> ConnectionsTableCtrl::columnWidths() const
{
    return std::vector<int>(m_widths.begin(), m_widths.end());
}

void ConnectionsTableCtrl::setColumns(
    const std::array<std::wstring, kColumnCount> &titles,
    const std::array<int, kColumnCount> &widths)
{
    m_titles = titles;
    m_widths = widths;
    updateScrollBars();
    Invalidate(FALSE);
}

void ConnectionsTableCtrl::setRows(std::vector<Row> rows)
{
    m_rows = std::move(rows);
    m_selected.assign(m_rows.size(), false);
    m_currentRow = -1;
    m_selectionMark = -1;
    m_scrollX = 0;
    m_scrollY = 0;
    updateScrollBars();
    Invalidate(FALSE);
}

void ConnectionsTableCtrl::setEmptyHint(std::wstring hint)
{
    if (m_emptyHint == hint)
        return;
    m_emptyHint = std::move(hint);
    if (m_rows.empty())
        Invalidate(FALSE);
}

void ConnectionsTableCtrl::setRowDotColor(int row, COLORREF color)
{
    if (row < 0 || row >= itemCount()
        || m_rows[static_cast<std::size_t>(row)].dotColor == color)
        return;
    m_rows[static_cast<std::size_t>(row)].dotColor = color;
    invalidateRow(row);
}

void ConnectionsTableCtrl::setSortIndicator(int column, bool ascending)
{
    m_sortColumn = column;
    m_sortAscending = ascending;
    Invalidate(FALSE);
}

void ConnectionsTableCtrl::setDragState(int sourceRow, int insertIndex)
{
    if (m_dragSourceRow == sourceRow && m_dragInsertIndex == insertIndex)
        return;
    m_dragSourceRow = sourceRow;
    m_dragInsertIndex = insertIndex;
    Invalidate(FALSE);
}

int ConnectionsTableCtrl::selectedCount() const
{
    return static_cast<int>(
        std::count(m_selected.begin(), m_selected.end(), true));
}

std::vector<int> ConnectionsTableCtrl::selectedIndices() const
{
    std::vector<int> indices;
    for (int i = 0; i < itemCount(); ++i) {
        if (m_selected[static_cast<std::size_t>(i)])
            indices.push_back(i);
    }
    return indices;
}

bool ConnectionsTableCtrl::isSelected(int row) const
{
    return row >= 0 && row < itemCount()
        && m_selected[static_cast<std::size_t>(row)];
}

void ConnectionsTableCtrl::notifySelectionChanged()
{
    if (onSelectionChanged)
        onSelectionChanged();
}

void ConnectionsTableCtrl::setSelected(int row, bool selected)
{
    if (row < 0 || row >= itemCount()
        || m_selected[static_cast<std::size_t>(row)] == selected)
        return;
    m_selected[static_cast<std::size_t>(row)] = selected;
    invalidateRow(row);
    notifySelectionChanged();
}

void ConnectionsTableCtrl::clearSelection()
{
    bool changed = false;
    for (int i = 0; i < itemCount(); ++i) {
        if (m_selected[static_cast<std::size_t>(i)]) {
            m_selected[static_cast<std::size_t>(i)] = false;
            invalidateRow(i);
            changed = true;
        }
    }
    if (changed)
        notifySelectionChanged();
}

void ConnectionsTableCtrl::setCurrentRow(int row)
{
    if (m_currentRow == row)
        return;
    const int previous = m_currentRow;
    m_currentRow = row;
    invalidateRow(previous);
    invalidateRow(row);
}

void ConnectionsTableCtrl::selectOnlyRow(int row)
{
    for (int i = 0; i < itemCount(); ++i) {
        const bool selected = i == row;
        if (m_selected[static_cast<std::size_t>(i)] != selected) {
            m_selected[static_cast<std::size_t>(i)] = selected;
            invalidateRow(i);
        }
    }
    setCurrentRow(row);
    m_selectionMark = row;
    notifySelectionChanged();
}

void ConnectionsTableCtrl::ensureVisible(int row)
{
    if (row < 0 || row >= itemCount())
        return;
    const int top = row * rowHeight();
    const int bottom = top + rowHeight();
    int scrollY = m_scrollY;
    if (top < scrollY)
        scrollY = top;
    else if (bottom > scrollY + rowsViewportHeight())
        scrollY = bottom - rowsViewportHeight();
    setScrollOffsets(m_scrollX, scrollY);
}

int ConnectionsTableCtrl::countPerPage() const
{
    return std::max(1, rowsViewportHeight() / std::max(1, rowHeight()));
}

int ConnectionsTableCtrl::columnWidth(int column) const
{
    if (column < 0 || column >= kColumnCount)
        return 0;
    return m_widths[static_cast<std::size_t>(column)];
}

void ConnectionsTableCtrl::setColumnWidth(int column, int width)
{
    if (column < 0 || column >= kColumnCount)
        return;
    width = std::max(Win10Theme::scale(kMinimumColumnWidth, dpi()), width);
    if (m_widths[static_cast<std::size_t>(column)] == width)
        return;
    m_widths[static_cast<std::size_t>(column)] = width;
    updateScrollBars();
    Invalidate(FALSE);
}

int ConnectionsTableCtrl::availableColumnWidth() const
{
    CRect window;
    GetWindowRect(&window);
    int width = window.Width() - 2 * borderThickness();
    // Rows viewport if no horizontal scrollbar: window height minus
    // border and header. Overflow there means the vertical
    // scrollbar takes its width from the columns.
    const int viewportHeight =
        window.Height() - 2 * borderThickness() - headerHeight();
    if (itemCount() * rowHeight() > viewportHeight)
        width -= ::GetSystemMetricsForDpi(SM_CXVSCROLL, dpi());
    return width;
}

void ConnectionsTableCtrl::hitTest(CPoint point, int &row, int &column) const
{
    row = connectionsTable::rowAtY(itemCount(), rowHeight(), rowsTop(),
                                   m_scrollY, point.y);
    column = connectionsTable::columnAtX(columnWidths(), borderThickness(),
                                         m_scrollX, point.x);
    const CRect content = contentRect();
    if (!content.PtInRect(point)) {
        row = -1;
        column = -1;
    }
}

bool ConnectionsTableCtrl::rowRect(int row, CRect &rect) const
{
    if (row < 0 || row >= itemCount())
        return false;
    const int top = rowsTop() + row * rowHeight() - m_scrollY;
    rect = CRect(borderThickness() - m_scrollX, top,
                 borderThickness() - m_scrollX
                     + connectionsTable::totalColumnWidth(columnWidths()),
                 top + rowHeight());
    return true;
}

void ConnectionsTableCtrl::invalidateRow(int row)
{
    CRect rect;
    if (GetSafeHwnd() && rowRect(row, rect)) {
        rect.left = contentRect().left;
        rect.right = contentRect().right;
        InvalidateRect(rect, FALSE);
    }
}

BOOL ConnectionsTableCtrl::OnEraseBkgnd(CDC *dc)
{
    UNREFERENCED_PARAMETER(dc);
    return TRUE; // OnPaint fills everything, double-buffered.
}

void ConnectionsTableCtrl::OnPaint()
{
    CPaintDC paintDc(this);
    CRect client;
    GetClientRect(&client);
    if (client.IsRectEmpty())
        return;
    // One double-buffered pass for border + header + rows: nothing
    // else paints this surface, so no hover/focus/erase repaint can
    // leave a border or cell half-erased.
    CDC memoryDc;
    CBitmap bitmap;
    if (!memoryDc.CreateCompatibleDC(&paintDc)
        || !bitmap.CreateCompatibleBitmap(&paintDc, client.Width(),
                                          client.Height())) {
        paint(paintDc, client);
        return;
    }
    CBitmap *oldBitmap = memoryDc.SelectObject(&bitmap);
    paint(memoryDc, client);
    paintDc.BitBlt(client.left, client.top, client.Width(), client.Height(),
                   &memoryDc, client.left, client.top, SRCCOPY);
    memoryDc.SelectObject(oldBitmap);
}

void ConnectionsTableCtrl::paint(CDC &dc, const CRect &client)
{
    dc.FillSolidRect(client, Win10Theme::kSurface);
    const CRect content = contentRect();
    if (CFont *font = GetFont())
        dc.SelectObject(font);
    dc.SetBkMode(TRANSPARENT);

    paintHeader(dc, content);
    paintRows(dc, content);

    // Outer border last, inset inside the client area: it is part
    // of this same paint, so it cannot be erased by another window
    // or repaint path the way the old NC ring was.
    const int border = borderThickness();
    CBrush brush(Win10Theme::kControlBorder);
    for (int i = 0; i < border; ++i) {
        CRect ring(client);
        ring.DeflateRect(i, i);
        dc.FrameRect(&ring, &brush);
    }
}

void ConnectionsTableCtrl::paintHeader(CDC &dc, const CRect &content)
{
    const UINT dpiValue = dpi();
    const CRect header(content.left, content.top, content.right,
                       content.top + headerHeight());
    const int savedDc = dc.SaveDC();
    dc.IntersectClipRect(header);

    int columnLeft = content.left - m_scrollX;
    for (int column = 0; column < kColumnCount; ++column) {
        const int width = m_widths[static_cast<std::size_t>(column)];
        CRect cell(columnLeft, header.top, columnLeft + width, header.bottom);
        columnLeft += width;
        // Small-caps feel: uppercase labels in the secondary color,
        // darker under the mouse. Hover is drawn here, in the same
        // pass as the border, so it cannot erase it.
        std::wstring text = m_titles[static_cast<std::size_t>(column)];
        for (wchar_t &ch : text)
            ch = static_cast<wchar_t>(std::towupper(ch));
        dc.SetTextColor(column == m_hoverColumn ? Win10Theme::kText
                                                 : Win10Theme::kTextSubtle);
        CRect label(cell);
        label.left += Win10Theme::scale(8, dpiValue);
        label.right -= Win10Theme::scale(4, dpiValue);
        const int cellDc = dc.SaveDC();
        dc.IntersectClipRect(cell);
        dc.DrawTextW(text.c_str(), &label,
                     DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        dc.RestoreDC(cellDc);
        if (column == m_sortColumn) {
            const int cx = cell.right - Win10Theme::scale(10, dpiValue);
            const int cy = cell.CenterPoint().y;
            const int half = Win10Theme::scale(4, dpiValue);
            const int dir = m_sortAscending ? -1 : 1;
            CBrush brush(Win10Theme::kTextSubtle);
            CBrush *oldBrush = dc.SelectObject(&brush);
            CPen pen(PS_SOLID, 1, Win10Theme::kTextSubtle);
            CPen *oldPen = dc.SelectObject(&pen);
            const CPoint points[3] = {
                CPoint(cx - half, cy - dir * half / 2),
                CPoint(cx + half, cy - dir * half / 2),
                CPoint(cx, cy + dir * half / 2),
            };
            dc.Polygon(points, 3);
            dc.SelectObject(oldPen);
            dc.SelectObject(oldBrush);
        }
    }

    CPen bottom(PS_SOLID, 1, Win10Theme::kBorder);
    CPen *oldPen = dc.SelectObject(&bottom);
    dc.MoveTo(header.left, header.bottom - 1);
    dc.LineTo(header.right, header.bottom - 1);
    dc.SelectObject(oldPen);
    dc.RestoreDC(savedDc);
}

void ConnectionsTableCtrl::paintRows(CDC &dc, const CRect &content)
{
    const UINT dpiValue = dpi();
    const CRect rowsArea(content.left, rowsTop(), content.right,
                         content.bottom);
    const int savedDc = dc.SaveDC();
    dc.IntersectClipRect(rowsArea);

    if (m_rows.empty()) {
        dc.SetTextColor(Win10Theme::kTextDisabled);
        dc.DrawTextW(m_emptyHint.c_str(), const_cast<CRect *>(&rowsArea),
                     DT_CENTER | DT_VCENTER | DT_SINGLELINE
                         | DT_END_ELLIPSIS);
        dc.RestoreDC(savedDc);
        return;
    }

    const connectionsTable::VisibleRows visible =
        connectionsTable::visibleRows(itemCount(), rowHeight(), rowsTop(),
                                      content.bottom, m_scrollY);
    for (int row = visible.first; row <= visible.last; ++row) {
        CRect item;
        rowRect(row, item);
        const bool selected = isSelected(row);
        const COLORREF background =
            selected ? Win10Theme::kBrandAccentLight : Win10Theme::kSurface;
        CRect fill(item);
        fill.left = content.left;
        fill.right = content.right;
        dc.FillSolidRect(fill, background);

        int columnLeft = content.left - m_scrollX;
        for (int column = 0; column < kColumnCount; ++column) {
            const int width = m_widths[static_cast<std::size_t>(column)];
            CRect cell(columnLeft, item.top, columnLeft + width, item.bottom);
            columnLeft += width;
            CRect label(cell);
            label.left += Win10Theme::scale(8, dpiValue);
            label.right -= Win10Theme::scale(4, dpiValue);
            if (column == 0) {
                // Status dot before the name; exact state is the
                // cell tooltip. Supersampled circle: GDI Ellipse at
                // ~10px reads as a square with nubs.
                const COLORREF dotColor =
                    m_rows[static_cast<std::size_t>(row)].dotColor;
                const int radius = Win10Theme::scale(5, dpiValue);
                const int cx = cell.left + Win10Theme::scale(12, dpiValue);
                const int cy = cell.CenterPoint().y;
                for (int y = cy - radius; y < cy + radius; ++y) {
                    for (int x = cx - radius; x < cx + radius; ++x) {
                        int coverage = 0;
                        for (int sy = 0; sy < 4; ++sy) {
                            for (int sx = 0; sx < 4; ++sx) {
                                const double dx = x + (sx + 0.5) / 4.0 - cx;
                                const double dy = y + (sy + 0.5) / 4.0 - cy;
                                if (dx * dx + dy * dy <= radius * radius)
                                    ++coverage;
                            }
                        }
                        if (coverage == 0)
                            continue;
                        const auto blend = [coverage](int fg, int bg) {
                            return (fg * coverage + bg * (16 - coverage)) / 16;
                        };
                        dc.FillSolidRect(x, y, 1, 1, RGB(
                            blend(GetRValue(dotColor), GetRValue(background)),
                            blend(GetGValue(dotColor), GetGValue(background)),
                            blend(GetBValue(dotColor), GetBValue(background))));
                    }
                }
                label.left = cx + radius + Win10Theme::scale(6, dpiValue);
            }
            dc.SetTextColor(column == 0 ? Win10Theme::kText
                                        : Win10Theme::kTextSubtle);
            // Clip to the cell: no column's text can paint into its
            // neighbour, whatever rect DrawText is handed.
            const int cellDc = dc.SaveDC();
            dc.IntersectClipRect(cell);
            const std::wstring &text =
                m_rows[static_cast<std::size_t>(row)]
                    .cells[static_cast<std::size_t>(column)];
            dc.DrawTextW(text.c_str(), &label,
                         DT_LEFT | DT_VCENTER | DT_SINGLELINE
                             | DT_END_ELLIPSIS);
            dc.RestoreDC(cellDc);
        }

        CPen separator(PS_SOLID, 1, Win10Theme::kBorderSubtle);
        CPen *oldPen = dc.SelectObject(&separator);
        dc.MoveTo(content.left, item.bottom - 1);
        dc.LineTo(content.right, item.bottom - 1);
        dc.SelectObject(oldPen);

        if (row == m_dragSourceRow) {
            CBrush frameBrush(Win10Theme::kBrandAccent);
            CRect frame(fill);
            frame.bottom = item.bottom;
            dc.FrameRect(&frame, &frameBrush);
        } else if (row == m_currentRow) {
            // Current-row marker: short brand bar at the left edge,
            // visible selected or not, so Space toggling from the
            // search box shows which row it acts on.
            CRect bar(content.left, item.top,
                      content.left + Win10Theme::scale(3, dpiValue),
                      item.bottom);
            dc.FillSolidRect(bar, Win10Theme::kBrandAccent);
        }
    }

    if (m_dragInsertIndex >= 0) {
        const int y = rowsTop() + m_dragInsertIndex * rowHeight() - m_scrollY;
        CRect line(content.left, y - 1, content.right, y + 2);
        dc.FillSolidRect(line, Win10Theme::kBrandAccent);
    }
    dc.RestoreDC(savedDc);
}

CImageList *ConnectionsTableCtrl::createDragImage(int row)
{
    CRect item;
    if (!rowRect(row, item))
        return nullptr;
    CClientDC clientDc(this);
    CDC memoryDc;
    CBitmap bitmap;
    const int width = std::min(static_cast<int>(item.Width()),
                               static_cast<int>(contentRect().Width()));
    if (!memoryDc.CreateCompatibleDC(&clientDc)
        || !bitmap.CreateCompatibleBitmap(&clientDc, width, item.Height()))
        return nullptr;
    CBitmap *oldBitmap = memoryDc.SelectObject(&bitmap);
    // Render the whole table into the bitmap offset so the row lands
    // at its origin; paint() is the only rendering path.
    CRect client;
    GetClientRect(&client);
    memoryDc.SetViewportOrg(-contentRect().left, -item.top);
    paint(memoryDc, client);
    memoryDc.SetViewportOrg(0, 0);
    memoryDc.SelectObject(oldBitmap);

    auto *imageList = new CImageList();
    if (!imageList->Create(width, item.Height(), ILC_COLOR32, 1, 0)
        || imageList->Add(&bitmap, RGB(0, 0, 0)) < 0) {
        delete imageList;
        return nullptr;
    }
    return imageList;
}

void ConnectionsTableCtrl::updateScrollBars()
{
    if (!GetSafeHwnd() || m_updatingScrollBars)
        return;
    m_updatingScrollBars = true;

    CRect window;
    GetWindowRect(&window);
    const int border = borderThickness();
    const int contentWidth =
        connectionsTable::totalColumnWidth(columnWidths());
    const int contentHeight = itemCount() * rowHeight();
    // Whether each scrollbar shows depends on the other; settle in
    // two passes like the native control does.
    bool needVertical = false;
    bool needHorizontal = false;
    for (int pass = 0; pass < 2; ++pass) {
        const int viewportWidth = window.Width() - 2 * border
            - (needVertical
                   ? ::GetSystemMetricsForDpi(SM_CXVSCROLL, dpi()) : 0);
        const int viewportHeight = window.Height() - 2 * border
            - headerHeight()
            - (needHorizontal
                   ? ::GetSystemMetricsForDpi(SM_CYHSCROLL, dpi()) : 0);
        needHorizontal = contentWidth > viewportWidth;
        needVertical = contentHeight > viewportHeight;
    }

    const bool verticalShown = (GetStyle() & WS_VSCROLL) != 0;
    const bool horizontalShown = (GetStyle() & WS_HSCROLL) != 0;
    if (verticalShown != needVertical)
        ShowScrollBar(SB_VERT, needVertical);
    if (horizontalShown != needHorizontal)
        ShowScrollBar(SB_HORZ, needHorizontal);

    m_scrollX = connectionsTable::clampScrollOffset(
        m_scrollX, contentWidth, columnsViewportWidth());
    m_scrollY = connectionsTable::clampScrollOffset(
        m_scrollY, contentHeight, rowsViewportHeight());

    SCROLLINFO info = {};
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    info.nMin = 0;
    info.nMax = std::max(0, contentHeight - 1);
    info.nPage = static_cast<UINT>(std::max(0, rowsViewportHeight()));
    info.nPos = m_scrollY;
    SetScrollInfo(SB_VERT, &info, TRUE);
    info.nMax = std::max(0, contentWidth - 1);
    info.nPage = static_cast<UINT>(std::max(0, columnsViewportWidth()));
    info.nPos = m_scrollX;
    SetScrollInfo(SB_HORZ, &info, TRUE);

    m_updatingScrollBars = false;
}

void ConnectionsTableCtrl::setScrollOffsets(int scrollX, int scrollY)
{
    scrollX = connectionsTable::clampScrollOffset(
        scrollX, connectionsTable::totalColumnWidth(columnWidths()),
        columnsViewportWidth());
    scrollY = connectionsTable::clampScrollOffset(
        scrollY, itemCount() * rowHeight(), rowsViewportHeight());
    if (scrollX == m_scrollX && scrollY == m_scrollY)
        return;
    m_scrollX = scrollX;
    m_scrollY = scrollY;
    SetScrollPos(SB_HORZ, m_scrollX, TRUE);
    SetScrollPos(SB_VERT, m_scrollY, TRUE);
    Invalidate(FALSE);
}

void ConnectionsTableCtrl::OnSize(UINT type, int cx, int cy)
{
    CWnd::OnSize(type, cx, cy);
    updateScrollBars();
    Invalidate(FALSE);
}

void ConnectionsTableCtrl::OnVScroll(UINT code, UINT position,
                                     CScrollBar *scrollBar)
{
    UNREFERENCED_PARAMETER(scrollBar);
    int scrollY = m_scrollY;
    const int page = rowsViewportHeight();
    switch (code) {
    case SB_LINEUP: scrollY -= rowHeight(); break;
    case SB_LINEDOWN: scrollY += rowHeight(); break;
    case SB_PAGEUP: scrollY -= page; break;
    case SB_PAGEDOWN: scrollY += page; break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: {
        SCROLLINFO info = {};
        info.cbSize = sizeof(info);
        info.fMask = SIF_TRACKPOS;
        GetScrollInfo(SB_VERT, &info);
        scrollY = info.nTrackPos;
        break;
    }
    case SB_TOP: scrollY = 0; break;
    case SB_BOTTOM: scrollY = itemCount() * rowHeight(); break;
    default: break;
    }
    UNREFERENCED_PARAMETER(position);
    setScrollOffsets(m_scrollX, scrollY);
}

void ConnectionsTableCtrl::OnHScroll(UINT code, UINT position,
                                     CScrollBar *scrollBar)
{
    UNREFERENCED_PARAMETER(scrollBar);
    UNREFERENCED_PARAMETER(position);
    int scrollX = m_scrollX;
    const int line = Win10Theme::scale(40, dpi());
    const int page = columnsViewportWidth();
    switch (code) {
    case SB_LINELEFT: scrollX -= line; break;
    case SB_LINERIGHT: scrollX += line; break;
    case SB_PAGELEFT: scrollX -= page; break;
    case SB_PAGERIGHT: scrollX += page; break;
    case SB_THUMBTRACK:
    case SB_THUMBPOSITION: {
        SCROLLINFO info = {};
        info.cbSize = sizeof(info);
        info.fMask = SIF_TRACKPOS;
        GetScrollInfo(SB_HORZ, &info);
        scrollX = info.nTrackPos;
        break;
    }
    case SB_LEFT: scrollX = 0; break;
    case SB_RIGHT:
        scrollX = connectionsTable::totalColumnWidth(columnWidths());
        break;
    default: break;
    }
    setScrollOffsets(scrollX, m_scrollY);
}

BOOL ConnectionsTableCtrl::OnMouseWheel(UINT flags, short delta, CPoint point)
{
    UNREFERENCED_PARAMETER(flags);
    UNREFERENCED_PARAMETER(point);
    UINT lines = 3;
    ::SystemParametersInfo(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
    const int amount = lines == WHEEL_PAGESCROLL
        ? rowsViewportHeight()
        : static_cast<int>(lines) * rowHeight();
    setScrollOffsets(m_scrollX, m_scrollY - delta * amount / WHEEL_DELTA);
    return TRUE;
}

void ConnectionsTableCtrl::OnMouseHWheel(UINT flags, short delta, CPoint point)
{
    UNREFERENCED_PARAMETER(flags);
    UNREFERENCED_PARAMETER(point);
    setScrollOffsets(m_scrollX + delta * Win10Theme::scale(40, dpi())
                         / WHEEL_DELTA,
                     m_scrollY);
}

int ConnectionsTableCtrl::dividerColumnAt(CPoint point) const
{
    const CRect content = contentRect();
    if (point.y < content.top || point.y >= content.top + headerHeight())
        return -1;
    const int grab = Win10Theme::scale(4, dpi());
    int columnLeft = content.left - m_scrollX;
    for (int column = 0; column < kColumnCount; ++column) {
        columnLeft += m_widths[static_cast<std::size_t>(column)];
        if (std::abs(point.x - columnLeft) <= grab)
            return column;
    }
    return -1;
}

void ConnectionsTableCtrl::OnLButtonDown(UINT flags, CPoint point)
{
    SetFocus();
    const CRect content = contentRect();
    if (point.y >= content.top && point.y < content.top + headerHeight()) {
        const int divider = dividerColumnAt(point);
        if (divider >= 0) {
            m_resizeColumn = divider;
            m_resizeStartX = point.x;
            m_resizeStartWidth = columnWidth(divider);
            SetCapture();
            return;
        }
        int row = -1;
        int column = -1;
        hitTest(point, row, column);
        m_pressedHeaderColumn = column;
        if (column >= 0)
            SetCapture();
        return;
    }

    int row = -1;
    int column = -1;
    hitTest(point, row, column);
    if (row < 0) {
        // Empty area below the rows clears the selection, like the
        // native list; the current row stays marked.
        if (content.PtInRect(point))
            clearSelection();
        return;
    }
    const bool control = (flags & MK_CONTROL) != 0;
    const bool shift = (flags & MK_SHIFT) != 0;
    if (shift && m_selectionMark >= 0) {
        const int first = std::min(m_selectionMark, row);
        const int last = std::max(m_selectionMark, row);
        for (int i = 0; i < itemCount(); ++i) {
            const bool selected = (i >= first && i <= last)
                || (control && isSelected(i));
            if (m_selected[static_cast<std::size_t>(i)] != selected) {
                m_selected[static_cast<std::size_t>(i)] = selected;
                invalidateRow(i);
            }
        }
        setCurrentRow(row);
        notifySelectionChanged();
    } else if (control) {
        m_selected[static_cast<std::size_t>(row)] = !isSelected(row);
        invalidateRow(row);
        setCurrentRow(row);
        m_selectionMark = row;
        notifySelectionChanged();
    } else {
        selectOnlyRow(row);
    }
    m_dragCandidateRow = row;
    m_dragCandidatePoint = point;
    SetCapture();
}

void ConnectionsTableCtrl::OnLButtonUp(UINT flags, CPoint point)
{
    UNREFERENCED_PARAMETER(flags);
    if (m_resizeColumn >= 0) {
        m_resizeColumn = -1;
        if (GetCapture() == this)
            ReleaseCapture();
        return;
    }
    if (m_pressedHeaderColumn >= 0) {
        int row = -1;
        int column = -1;
        hitTest(point, row, column);
        const int pressed = m_pressedHeaderColumn;
        m_pressedHeaderColumn = -1;
        if (GetCapture() == this)
            ReleaseCapture();
        if (column == pressed && onColumnClicked)
            onColumnClicked(pressed);
        return;
    }
    m_dragCandidateRow = -1;
    if (GetCapture() == this)
        ReleaseCapture();
}

void ConnectionsTableCtrl::OnLButtonDblClk(UINT flags, CPoint point)
{
    UNREFERENCED_PARAMETER(flags);
    const int divider = dividerColumnAt(point);
    if (divider >= 0) {
        // Fit the column to its widest cell (header included), the
        // native header's divider double-click.
        CClientDC dc(this);
        if (CFont *font = GetFont())
            dc.SelectObject(font);
        int width = 0;
        std::wstring title = m_titles[static_cast<std::size_t>(divider)];
        for (wchar_t &ch : title)
            ch = static_cast<wchar_t>(std::towupper(ch));
        width = std::max(width, static_cast<int>(dc.GetTextExtent(title.c_str(),
                static_cast<int>(title.size())).cx));
        for (const Row &row : m_rows) {
            const std::wstring &cell =
                row.cells[static_cast<std::size_t>(divider)];
            width = std::max(width, static_cast<int>(dc.GetTextExtent(
                cell.c_str(), static_cast<int>(cell.size())).cx));
        }
        int padding = Win10Theme::scale(12, dpi());
        if (divider == 0)
            padding += Win10Theme::scale(18, dpi()); // status dot
        setColumnWidth(divider, width + padding);
        return;
    }
    int row = -1;
    int column = -1;
    hitTest(point, row, column);
    if (row >= 0 && onItemDoubleClicked)
        onItemDoubleClicked(row);
}

void ConnectionsTableCtrl::OnRButtonDown(UINT flags, CPoint point)
{
    UNREFERENCED_PARAMETER(flags);
    SetFocus();
    int row = -1;
    int column = -1;
    hitTest(point, row, column);
    if (row < 0)
        return;
    selectOnlyRow(row);
    CPoint screenPoint(point);
    ClientToScreen(&screenPoint);
    if (onItemRightClicked)
        onItemRightClicked(row, screenPoint);
}

void ConnectionsTableCtrl::OnMouseMove(UINT flags, CPoint point)
{
    if (!m_trackingMouseLeave) {
        TRACKMOUSEEVENT track = {};
        track.cbSize = sizeof(track);
        track.dwFlags = TME_LEAVE;
        track.hwndTrack = GetSafeHwnd();
        m_trackingMouseLeave = ::TrackMouseEvent(&track) != FALSE;
    }

    if (m_resizeColumn >= 0) {
        setColumnWidth(m_resizeColumn,
                       m_resizeStartWidth + (point.x - m_resizeStartX));
        return;
    }
    if (m_dragCandidateRow >= 0 && (flags & MK_LBUTTON)) {
        const int thresholdX = ::GetSystemMetricsForDpi(SM_CXDRAG, dpi());
        const int thresholdY = ::GetSystemMetricsForDpi(SM_CYDRAG, dpi());
        if (std::abs(point.x - m_dragCandidatePoint.x) > thresholdX
            || std::abs(point.y - m_dragCandidatePoint.y) > thresholdY) {
            const int row = m_dragCandidateRow;
            m_dragCandidateRow = -1;
            if (GetCapture() == this)
                ReleaseCapture();
            CPoint screenPoint(point);
            ClientToScreen(&screenPoint);
            if (onBeginDrag)
                onBeginDrag(row, screenPoint);
            return;
        }
    }

    int row = -1;
    int column = -1;
    hitTest(point, row, column);
    const int hoverColumn =
        (point.y < rowsTop()) ? column : -1;
    if (hoverColumn != m_hoverColumn) {
        m_hoverColumn = hoverColumn;
        CRect header = contentRect();
        header.bottom = header.top + headerHeight();
        InvalidateRect(header, FALSE);
    }
    m_hoverRow = row;
    if (row != m_tooltipRow || column != m_tooltipColumn) {
        m_tooltipRow = row;
        m_tooltipColumn = column;
        if (m_tooltip.GetSafeHwnd()) {
            const std::wstring text =
                (row >= 0 && column >= 0 && tooltipText)
                    ? tooltipText(row, column) : std::wstring();
            m_tooltip.UpdateTipText(text.c_str(), this);
        }
    }
    CWnd::OnMouseMove(flags, point);
}

void ConnectionsTableCtrl::OnMouseLeave()
{
    m_trackingMouseLeave = false;
    m_hoverRow = -1;
    m_tooltipRow = -1;
    m_tooltipColumn = -1;
    if (m_hoverColumn >= 0) {
        m_hoverColumn = -1;
        CRect header = contentRect();
        header.bottom = header.top + headerHeight();
        InvalidateRect(header, FALSE);
    }
}

BOOL ConnectionsTableCtrl::OnSetCursor(CWnd *window, UINT hitTestCode,
                                       UINT message)
{
    if (hitTestCode == HTCLIENT) {
        CPoint point;
        ::GetCursorPos(&point);
        ScreenToClient(&point);
        if (dividerColumnAt(point) >= 0) {
            ::SetCursor(::LoadCursor(nullptr, IDC_SIZEWE));
            return TRUE;
        }
    }
    return CWnd::OnSetCursor(window, hitTestCode, message);
}

void ConnectionsTableCtrl::OnChar(UINT ch, UINT repeatCount, UINT flags)
{
    UNREFERENCED_PARAMETER(repeatCount);
    UNREFERENCED_PARAMETER(flags);
    // Type-ahead like the native list: jump to the next row whose
    // name starts with the typed character.
    if (ch < L' ' || itemCount() == 0)
        return;
    const wchar_t needle =
        static_cast<wchar_t>(std::towlower(static_cast<wchar_t>(ch)));
    for (int step = 1; step <= itemCount(); ++step) {
        const int row = (std::max(m_currentRow, -1) + step) % itemCount();
        const std::wstring &name =
            m_rows[static_cast<std::size_t>(row)].cells[0];
        if (!name.empty()
            && std::towlower(name.front()) == needle) {
            selectOnlyRow(row);
            ensureVisible(row);
            return;
        }
    }
}

UINT ConnectionsTableCtrl::OnGetDlgCode()
{
    // Arrows only: Enter must stay the dialog's default button
    // (Connect) and Esc its cancel; plain letters still arrive as
    // WM_CHAR for type-ahead.
    return DLGC_WANTARROWS;
}

void ConnectionsTableCtrl::OnCaptureChanged(CWnd *window)
{
    if (window != this) {
        m_resizeColumn = -1;
        m_pressedHeaderColumn = -1;
        m_dragCandidateRow = -1;
    }
    CWnd::OnCaptureChanged(window);
}

void ConnectionsTableCtrl::OnDestroy()
{
    if (m_tooltip.GetSafeHwnd())
        m_tooltip.DestroyWindow();
    CWnd::OnDestroy();
}
