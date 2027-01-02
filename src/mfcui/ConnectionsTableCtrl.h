#pragma once

#include <afxcmn.h>
#include <afxwin.h>

#include <array>
#include <functional>
#include <string>
#include <vector>

// Owner-drawn Connections table: header, rows and the outer border
// are painted in one double-buffered pass over the client area, the
// border inset inside it. This replaces the SysListView32 + header
// child + NC border ring, whose four paint paths (themed NC paint,
// parent background erase, header hover repaint, list client paint)
// kept erasing each other's pixels: borders vanishing on hover,
// the header top border white-filled under the mouse, long cell
// text drawing into the next column. With one paint path that bug
// class has nowhere to live.
//
// Scope is deliberately this one surface (owner decision
// 2027-01-02): no layout engine, no theme system, no generic grid.
// Editing, menus, tooltips and the scrollbars stay native; only
// the table surface is self-painted. The control subclasses the
// dialog's placeholder Static (SS_NOTIFY | WS_TABSTOP |
// WS_VSCROLL | WS_HSCROLL in the .rc), which keeps the dialog's
// tab order without registering a window class.
//
// Cost vs SysListView32: selection/scrolling/hit-testing are ours
// (geometry in common/ui/ConnectionsTableGeometry, unit-tested),
// and the native ListView accessibility tree (MSAA/UIA rows and
// cells) is not reproduced.
class ConnectionsTableCtrl : public CWnd
{
public:
    static constexpr int kColumnCount = 4;

    struct Row
    {
        std::array<std::wstring, kColumnCount> cells;
        COLORREF dotColor = RGB(160, 160, 160);
    };

    // Wired by the dialog; all optional.
    std::function<void()> onSelectionChanged;
    std::function<void(int column)> onColumnClicked;
    std::function<void(int row)> onItemDoubleClicked;
    std::function<void(int row, CPoint screenPoint)> onItemRightClicked;
    std::function<void(int row, CPoint screenPoint)> onBeginDrag;
    std::function<std::wstring(int row, int column)> tooltipText;

    void setColumns(const std::array<std::wstring, kColumnCount> &titles,
                    const std::array<int, kColumnCount> &widths);
    void setRows(std::vector<Row> rows);
    void setEmptyHint(std::wstring hint);
    void setRowDotColor(int row, COLORREF color);
    void setSortIndicator(int column, bool ascending);
    // Drag reorder visuals: source row framed, insert marker line.
    // insertIndex -1 hides the marker.
    void setDragState(int sourceRow, int insertIndex);

    int itemCount() const { return static_cast<int>(m_rows.size()); }
    int selectedCount() const;
    std::vector<int> selectedIndices() const;
    bool isSelected(int row) const;
    int currentRow() const { return m_currentRow; }
    int selectionMark() const { return m_selectionMark; }
    void setSelectionMark(int row) { m_selectionMark = row; }

    // Selection/current changes repaint the affected rows and fire
    // onSelectionChanged (except setRows, which resets silently;
    // the dialog refreshes button states itself there).
    void setSelected(int row, bool selected);
    void clearSelection();
    void setCurrentRow(int row);
    void selectOnlyRow(int row);

    void ensureVisible(int row);
    int countPerPage() const;
    int columnWidth(int column) const;
    void setColumnWidth(int column, int width);
    // Width the columns may occupy without a horizontal scrollbar
    // or a blank strip: client width inside the border, minus the
    // vertical scrollbar when the rows overflow. Predicted from the
    // row count, like the old listAvailableWidth, so column fitting
    // does not depend on whether the scrollbar has appeared yet.
    int availableColumnWidth() const;

    // Client-coordinate hit test; row -1 in the header/empty area,
    // column -1 on the border or past the last column.
    void hitTest(CPoint point, int &row, int &column) const;
    bool rowRect(int row, CRect &rect) const;
    void invalidateRow(int row);
    // Row snapshot for the drag ghost; caller owns the image list.
    CImageList *createDragImage(int row);

protected:
    void PreSubclassWindow() override;
    BOOL PreTranslateMessage(MSG *msg) override;

    afx_msg void OnPaint();
    afx_msg BOOL OnEraseBkgnd(CDC *dc);
    afx_msg void OnSize(UINT type, int cx, int cy);
    afx_msg void OnLButtonDown(UINT flags, CPoint point);
    afx_msg void OnLButtonUp(UINT flags, CPoint point);
    afx_msg void OnLButtonDblClk(UINT flags, CPoint point);
    afx_msg void OnRButtonDown(UINT flags, CPoint point);
    afx_msg void OnMouseMove(UINT flags, CPoint point);
    afx_msg void OnMouseLeave();
    afx_msg BOOL OnSetCursor(CWnd *window, UINT hitTest, UINT message);
    afx_msg BOOL OnMouseWheel(UINT flags, short delta, CPoint point);
    afx_msg void OnMouseHWheel(UINT flags, short delta, CPoint point);
    afx_msg void OnVScroll(UINT code, UINT position, CScrollBar *scrollBar);
    afx_msg void OnHScroll(UINT code, UINT position, CScrollBar *scrollBar);
    afx_msg void OnChar(UINT ch, UINT repeatCount, UINT flags);
    afx_msg UINT OnGetDlgCode();
    afx_msg void OnCaptureChanged(CWnd *window);
    afx_msg void OnDestroy();

    DECLARE_MESSAGE_MAP()

private:
    UINT dpi() const;
    int borderThickness() const;
    int headerHeight() const;
    int rowHeight() const;
    CRect contentRect() const;   // inside the border
    int rowsTop() const;         // client y of row 0 before scroll
    int rowsViewportHeight() const;
    int columnsViewportWidth() const;
    std::vector<int> columnWidths() const;
    int dividerColumnAt(CPoint point) const; // column whose right edge is under point, -1
    void paint(CDC &dc, const CRect &clientRect);
    void paintHeader(CDC &dc, const CRect &content);
    void paintRows(CDC &dc, const CRect &content);
    void updateScrollBars();
    void setScrollOffsets(int scrollX, int scrollY);
    void notifySelectionChanged();

    std::array<std::wstring, kColumnCount> m_titles;
    std::array<int, kColumnCount> m_widths = {150, 170, 100, 150};
    std::vector<Row> m_rows;
    std::vector<bool> m_selected;
    std::wstring m_emptyHint;
    int m_currentRow = -1;
    int m_selectionMark = -1;
    int m_sortColumn = -1;
    bool m_sortAscending = true;
    int m_scrollX = 0;
    int m_scrollY = 0;
    int m_hoverRow = -1;
    int m_hoverColumn = -1;
    int m_tooltipRow = -1;
    int m_tooltipColumn = -1;
    int m_dragSourceRow = -1;
    int m_dragInsertIndex = -1;

    // Mouse interaction state.
    int m_pressedHeaderColumn = -1;
    int m_resizeColumn = -1;
    int m_resizeStartX = 0;
    int m_resizeStartWidth = 0;
    int m_dragCandidateRow = -1;
    CPoint m_dragCandidatePoint;
    bool m_trackingMouseLeave = false;
    bool m_updatingScrollBars = false;

    CToolTipCtrl m_tooltip;
};
