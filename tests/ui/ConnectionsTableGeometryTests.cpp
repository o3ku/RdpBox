#include <cassert>

#include "common/ui/ConnectionsTableGeometry.h"

using namespace connectionsTable;

int main()
{
    const std::vector<int> widths = {150, 170, 100, 150};

    assert(totalColumnWidth(widths) == 570);
    assert(columnLeft(widths, 0) == 0);
    assert(columnLeft(widths, 2) == 320);
    assert(columnLeft(widths, 4) == 570);

    // Border inset 1, no horizontal scroll.
    assert(columnAtX(widths, 1, 0, 0) == -1);
    assert(columnAtX(widths, 1, 0, 1) == 0);
    assert(columnAtX(widths, 1, 0, 150) == 0);
    assert(columnAtX(widths, 1, 0, 151) == 1);
    assert(columnAtX(widths, 1, 0, 570) == 3);
    assert(columnAtX(widths, 1, 0, 571) == -1);
    // Scrolled right by 100: the same client x lands one column over.
    assert(columnAtX(widths, 1, 100, 1) == 0);
    assert(columnAtX(widths, 1, 100, 51) == 1);
    assert(columnAtX(widths, 1, 570, 1) == -1);

    // Header 28 + border 1: rows start at y=29, 25px each.
    assert(rowAtY(3, 25, 29, 0, 28) == -1);
    assert(rowAtY(3, 25, 29, 0, 29) == 0);
    assert(rowAtY(3, 25, 29, 0, 53) == 0);
    assert(rowAtY(3, 25, 29, 0, 54) == 1);
    assert(rowAtY(3, 25, 29, 0, 103) == 2);
    assert(rowAtY(3, 25, 29, 0, 104) == -1);
    assert(rowAtY(0, 25, 29, 0, 29) == -1);
    // Scrolled down one row.
    assert(rowAtY(3, 25, 29, 25, 29) == 1);

    const VisibleRows all = visibleRows(18, 25, 29, 29 + 180, 0);
    assert(all.first == 0 && all.last == 7);
    const VisibleRows scrolled = visibleRows(18, 25, 29, 29 + 180, 250);
    assert(scrolled.first == 10 && scrolled.last == 17);
    const VisibleRows none = visibleRows(0, 25, 29, 209, 0);
    assert(none.last < none.first);

    assert(clampScrollOffset(-5, 450, 180) == 0);
    assert(clampScrollOffset(100, 450, 180) == 100);
    assert(clampScrollOffset(999, 450, 180) == 270);
    assert(clampScrollOffset(50, 100, 180) == 0);

    assert(insertIndexAtY(3, 25, 29, 0, 0) == 0);
    assert(insertIndexAtY(3, 25, 29, 0, 29) == 0);
    assert(insertIndexAtY(3, 25, 29, 0, 40) == 0);
    assert(insertIndexAtY(3, 25, 29, 0, 41) == 1);
    assert(insertIndexAtY(3, 25, 29, 0, 200) == 3);
    assert(insertIndexAtY(0, 25, 29, 0, 29) == 0);

    return 0;
}
