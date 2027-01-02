#pragma once

#include <cstddef>
#include <vector>

// Pure geometry for the owner-drawn Connections table: column/row
// hit testing and scroll clamping, kept out of the MFC control so
// it is unit-testable without a window. All values are pixels in
// the table's client coordinates; the caller supplies the border
// inset, header height, row height and scroll offsets it paints
// with, so hit testing can never drift from painting.
namespace connectionsTable
{

// Left edge of a column in content coordinates (before scroll).
int columnLeft(const std::vector<int> &widths, int column);

// Total content width of all columns.
int totalColumnWidth(const std::vector<int> &widths);

// Column under a client x, or -1 when x is on the border or past
// the last column. contentLeft is the client x where column 0
// starts before scrolling (the border inset).
int columnAtX(const std::vector<int> &widths, int contentLeft,
              int scrollX, int x);

// Row under a client y, or -1 when y is in the header, on the
// border, or past the last row. contentTop is the client y where
// row 0 starts before scrolling (border + header height).
int rowAtY(int rowCount, int rowHeight, int contentTop, int scrollY,
           int y);

// First/last (inclusive) rows intersecting the viewport
// [contentTop, contentBottom); last < first when nothing shows.
struct VisibleRows
{
    int first = 0;
    int last = -1;
};
VisibleRows visibleRows(int rowCount, int rowHeight, int contentTop,
                        int contentBottom, int scrollY);

// Scroll offset clamped to [0, content - viewport]; 0 when the
// content fits.
int clampScrollOffset(int offset, int contentSize, int viewportSize);

// Insert position (0..rowCount) for a drag marker at client y:
// the row whose upper half contains y inserts before it, lower
// half after it; above the first row is 0, below the last is
// rowCount.
int insertIndexAtY(int rowCount, int rowHeight, int contentTop,
                   int scrollY, int y);

} // namespace connectionsTable
