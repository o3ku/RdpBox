#pragma once

#include "common/NativeTypes.h"

#include <algorithm>
#include <cmath>

namespace rdp::display_scale
{
// The scale factors a monitor layout may carry (MS-RDPEDISP /
// MS-RDPBCGR): DesktopScaleFactor is a percentage in [100, 500];
// DeviceScaleFactor must be exactly 100, 140 or 180, and any other value
// makes the server ignore both factors. The remote desktop is sized in
// physical pixels and these factors tell the server to render its UI at
// the matching scale, so text stays crisp at the local apparent size
// instead of being bitmap-stretched by the client OS.
struct DisplayScaleFactors
{
    int desktopPercent = 100;
    int devicePercent = 100;
};

inline int normalizedDesktopScalePercent(int percent)
{
    return percent <= 0 ? 100 : std::clamp(percent, 100, 500);
}

inline int deviceScalePercentForDesktop(int desktopPercent)
{
    // Thresholds mirror the native clients (mstsc/FreeRDP): the device
    // factor only picks asset sizes, so it snaps to the nearest step.
    const int desktop = normalizedDesktopScalePercent(desktopPercent);
    if (desktop < 120)
        return 100;
    if (desktop <= 160)
        return 140;
    return 180;
}

inline DisplayScaleFactors displayScaleFactors(int desktopPercent)
{
    const int desktop = normalizedDesktopScalePercent(desktopPercent);
    return {desktop, deviceScalePercentForDesktop(desktop)};
}

// 96 DPI is 100%; 120 DPI (the common 125% setting) must stay 125.
inline int scalePercentForDpi(int dpi)
{
    return dpi <= 0 ? 100
                    : normalizedDesktopScalePercent(
                          static_cast<int>(std::lround(dpi * 100.0 / 96.0)));
}

// Logical (device-independent) view geometry to the physical pixels the
// remote desktop is sized and addressed in. A non-positive ratio means
// "unknown" and maps 1:1 rather than collapsing the size.
inline SizeI physicalSizeForLogical(SizeI logical, double ratio)
{
    const double scale = ratio > 0 ? ratio : 1.0;
    return {static_cast<int>(std::lround(logical.width * scale)),
            static_cast<int>(std::lround(logical.height * scale))};
}

inline PointI physicalPointForLogical(PointI logical, double ratio)
{
    const double scale = ratio > 0 ? ratio : 1.0;
    return {static_cast<int>(std::lround(logical.x * scale)),
            static_cast<int>(std::lround(logical.y * scale))};
}
}
