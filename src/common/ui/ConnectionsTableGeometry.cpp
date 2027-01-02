#include "common/ui/ConnectionsTableGeometry.h"

#include <algorithm>

namespace connectionsTable
{

int columnLeft(const std::vector<int> &widths, int column)
{
    int left = 0;
    const int count = std::min(column, static_cast<int>(widths.size()));
    for (int i = 0; i < count; ++i)
        left += std::max(0, widths[static_cast<std::size_t>(i)]);
    return left;
}

int totalColumnWidth(const std::vector<int> &widths)
{
    return columnLeft(widths, static_cast<int>(widths.size()));
}

int columnAtX(const std::vector<int> &widths, int contentLeft,
              int scrollX, int x)
{
    const int contentX = x - contentLeft + scrollX;
    if (contentX < 0)
        return -1;
    int left = 0;
    for (int i = 0; i < static_cast<int>(widths.size()); ++i) {
        const int width = std::max(0, widths[static_cast<std::size_t>(i)]);
        if (contentX < left + width)
            return i;
        left += width;
    }
    return -1;
}

int rowAtY(int rowCount, int rowHeight, int contentTop, int scrollY,
           int y)
{
    if (rowCount <= 0 || rowHeight <= 0)
        return -1;
    const int contentY = y - contentTop + scrollY;
    if (contentY < 0)
        return -1;
    const int row = contentY / rowHeight;
    return row < rowCount ? row : -1;
}

VisibleRows visibleRows(int rowCount, int rowHeight, int contentTop,
                        int contentBottom, int scrollY)
{
    VisibleRows rows;
    if (rowCount <= 0 || rowHeight <= 0 || contentBottom <= contentTop)
        return rows;
    rows.first = std::clamp(scrollY / rowHeight, 0, rowCount - 1);
    const int lastVisibleOffset = scrollY + (contentBottom - contentTop) - 1;
    rows.last = std::clamp(lastVisibleOffset / rowHeight, 0, rowCount - 1);
    if (rows.last < rows.first)
        rows.last = rows.first - 1;
    return rows;
}

int clampScrollOffset(int offset, int contentSize, int viewportSize)
{
    const int maximum = std::max(0, contentSize - viewportSize);
    return std::clamp(offset, 0, maximum);
}

int insertIndexAtY(int rowCount, int rowHeight, int contentTop,
                   int scrollY, int y)
{
    if (rowCount <= 0 || rowHeight <= 0)
        return 0;
    const int contentY = y - contentTop + scrollY;
    if (contentY < 0)
        return 0;
    const int row = contentY / rowHeight;
    if (row >= rowCount)
        return rowCount;
    const int withinRow = contentY - row * rowHeight;
    return withinRow < rowHeight / 2 ? row : row + 1;
}

} // namespace connectionsTable
