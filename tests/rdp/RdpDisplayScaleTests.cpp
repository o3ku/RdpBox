#include <cassert>
#include <cstdio>
#include <cstdlib>

#include "common/rdp/RdpDisplayScale.h"

#undef assert
#define assert(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", #condition, __FILE__, __LINE__); std::exit(EXIT_FAILURE); } } while (false)

int main()
{
    using namespace rdp::display_scale;

    // Desktop factor: exact percentage inside the protocol range.
    assert(normalizedDesktopScalePercent(0) == 100);
    assert(normalizedDesktopScalePercent(-125) == 100);
    assert(normalizedDesktopScalePercent(90) == 100);
    assert(normalizedDesktopScalePercent(100) == 100);
    assert(normalizedDesktopScalePercent(125) == 125);
    assert(normalizedDesktopScalePercent(150) == 150);
    assert(normalizedDesktopScalePercent(500) == 500);
    assert(normalizedDesktopScalePercent(600) == 500);

    // Device factor: only 100/140/180 are protocol-valid.
    assert(deviceScalePercentForDesktop(100) == 100);
    assert(deviceScalePercentForDesktop(119) == 100);
    assert(deviceScalePercentForDesktop(120) == 140);
    assert(deviceScalePercentForDesktop(125) == 140);
    assert(deviceScalePercentForDesktop(150) == 140);
    assert(deviceScalePercentForDesktop(160) == 140);
    assert(deviceScalePercentForDesktop(161) == 180);
    assert(deviceScalePercentForDesktop(200) == 180);
    assert(displayScaleFactors(125).desktopPercent == 125);
    assert(displayScaleFactors(125).devicePercent == 140);
    assert(displayScaleFactors(100).devicePercent == 100);

    // Monitor DPI to percent, 125% included.
    assert(scalePercentForDpi(0) == 100);
    assert(scalePercentForDpi(96) == 100);
    assert(scalePercentForDpi(120) == 125);
    assert(scalePercentForDpi(144) == 150);
    assert(scalePercentForDpi(168) == 175);
    assert(scalePercentForDpi(192) == 200);

    // Logical view geometry to physical remote-desktop pixels.
    assert((physicalSizeForLogical(SizeI{1280, 800}, 1.25) == SizeI{1600, 1000}));
    assert((physicalSizeForLogical(SizeI{1280, 800}, 1.0) == SizeI{1280, 800}));
    assert((physicalSizeForLogical(SizeI{1280, 800}, 0.0) == SizeI{1280, 800}));
    const PointI scaled125 = physicalPointForLogical(PointI{100, 40}, 1.25);
    assert(scaled125.x == 125 && scaled125.y == 50);
    const PointI scaled150 = physicalPointForLogical(PointI{100, 40}, 1.5);
    assert(scaled150.x == 150 && scaled150.y == 60);

    return 0;
}
