#include "RdpFrameDirtyCopy.h"

#include "common/rdp/FrameBufferMemory.h"

#include <algorithm>
#include <cstring>

namespace rdp::session_view
{
namespace
{
bool clippedRect(const RECT &rect, int width, int height, RECT &out)
{
    out.left = std::clamp<long>(rect.left, 0, width);
    out.top = std::clamp<long>(rect.top, 0, height);
    out.right = std::clamp<long>(rect.right, 0, width);
    out.bottom = std::clamp<long>(rect.bottom, 0, height);
    return out.left < out.right && out.top < out.bottom;
}

bool frameBytesSufficient(const FrameBuffer &frame)
{
    if (frame.width <= 0 || frame.height <= 0 || frame.stride <= 0)
        return false;

    const std::size_t required = static_cast<std::size_t>(frame.stride)
        * static_cast<std::size_t>(frame.height);
    return frame.pixels.size() >= required;
}
}

RECT fullFrameRect(int width, int height)
{
    RECT rect = {};
    rect.left = 0;
    rect.top = 0;
    rect.right = width;
    rect.bottom = height;
    return rect;
}

std::vector<RECT> clipDirtyRects(const RECT *rects, int count, int width, int height)
{
    std::vector<RECT> clipped;
    if (!rects || count <= 0 || width <= 0 || height <= 0)
        return clipped;

    clipped.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        RECT rect = {};
        if (clippedRect(rects[i], width, height, rect))
            clipped.push_back(rect);
    }
    return clipped;
}

void accumulateDirtyRects(std::vector<RECT> &accumulated, const std::vector<RECT> &batch,
                          int width, int height)
{
    accumulated.insert(accumulated.end(), batch.begin(), batch.end());
    if (accumulated.size() > kMaxDirtyRects) {
        accumulated.assign(1, fullFrameRect(width, height));
    }
}

bool copyDirtyRects(FrameBuffer &target, const FrameBuffer &source,
                    const std::vector<RECT> &rects)
{
    if (target.width != source.width || target.height != source.height)
        return false;
    if (!frameBytesSufficient(target) || !frameBytesSufficient(source))
        return false;

    for (const RECT &raw : rects) {
        RECT rect = {};
        if (!clippedRect(raw, target.width, target.height, rect))
            continue;

        const std::size_t rowBytes = static_cast<std::size_t>(rect.right - rect.left) * 4;
        const std::size_t xOffset = static_cast<std::size_t>(rect.left) * 4;
        for (long y = rect.top; y < rect.bottom; ++y) {
            const std::size_t targetOffset =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(target.stride) + xOffset;
            const std::size_t sourceOffset =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(source.stride) + xOffset;
            if (targetOffset + rowBytes > target.pixels.size()
                || sourceOffset + rowBytes > source.pixels.size())
                return false;
            std::memcpy(target.pixels.data() + targetOffset,
                        source.pixels.data() + sourceOffset, rowBytes);
        }
    }
    return true;
}

bool copyDirtyRectsFromRaw(FrameBuffer &target, const std::uint8_t *source, int sourceStride,
                           const std::vector<RECT> &rects)
{
    if (!source || sourceStride <= 0 || !frameBytesSufficient(target))
        return false;

    for (const RECT &raw : rects) {
        RECT rect = {};
        if (!clippedRect(raw, target.width, target.height, rect))
            continue;

        const std::size_t rowBytes = static_cast<std::size_t>(rect.right - rect.left) * 4;
        const std::size_t xOffset = static_cast<std::size_t>(rect.left) * 4;
        for (long y = rect.top; y < rect.bottom; ++y) {
            const std::size_t targetOffset =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(target.stride) + xOffset;
            if (targetOffset + rowBytes > target.pixels.size())
                return false;
            std::memcpy(target.pixels.data() + targetOffset,
                        source + static_cast<std::size_t>(y)
                                * static_cast<std::size_t>(sourceStride)
                            + xOffset,
                        rowBytes);
        }
    }
    return true;
}

void presentFrame(FrameBuffer &target, const FrameBuffer &source,
                  const std::vector<RECT> &rects)
{
    if (target.width != source.width || target.height != source.height) {
        FrameBufferMemory::resize(target, source.width, source.height, source.stride,
                                  source.pixels.size());
        const std::size_t bytes = std::min(target.pixels.size(), source.pixels.size());
        if (bytes > 0)
            std::memcpy(target.pixels.data(), source.pixels.data(), bytes);
        return;
    }

    // An empty list means "everything changed"; normalize it before the row
    // copy so a stride mismatch cannot turn it into "nothing changed".
    std::vector<RECT> effective = rects;
    if (effective.empty())
        effective.push_back(fullFrameRect(target.width, target.height));

    // A flat memcpy is only valid when the rows line up.
    const bool singleFullRect =
        effective.size() == 1 && effective.front().left <= 0 && effective.front().top <= 0
        && effective.front().right >= target.width && effective.front().bottom >= target.height;
    if (target.stride == source.stride && singleFullRect) {
        const std::size_t bytes = std::min(target.pixels.size(), source.pixels.size());
        if (bytes > 0)
            std::memcpy(target.pixels.data(), source.pixels.data(), bytes);
        return;
    }

    if (!copyDirtyRects(target, source, effective)) {
        // Dimensions match but a buffer is short; the row copy is the only
        // safe fallback and it re-checks the bounds, so a second failure
        // leaves the previous frame on screen instead of overrunning.
        const std::vector<RECT> full{fullFrameRect(target.width, target.height)};
        static_cast<void>(copyDirtyRects(target, source, full));
    }
}
}
