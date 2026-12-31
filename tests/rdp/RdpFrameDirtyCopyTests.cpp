#undef NDEBUG
#include <cassert>
#include <algorithm>

#include "common/rdp/FrameBufferMemory.h"
#include "common/rdp/RdpFrameDirtyCopy.h"

namespace
{
FrameBuffer frame(int width, int height, int stride, std::uint8_t value)
{
    FrameBuffer result;
    FrameBufferMemory::resize(result, width, height, stride,
                              static_cast<std::size_t>(stride) * height);
    std::fill(result.pixels.begin(), result.pixels.end(), value);
    return result;
}

std::uint8_t pixel(const FrameBuffer &buffer, int x, int y)
{
    return buffer.pixels[static_cast<std::size_t>(y) * buffer.stride + x * 4];
}

RECT rect(long left, long top, long right, long bottom)
{
    RECT result = {};
    result.left = left;
    result.top = top;
    result.right = right;
    result.bottom = bottom;
    return result;
}
}

int main()
{
    using namespace rdp::session_view;

    {
        const RECT same = frameRectInView(rect(-2, 1, 8, 5), {8, 4}, {8, 4});
        assert(same.left == 0 && same.top == 1 && same.right == 8 && same.bottom == 4);
        const RECT scaled = frameRectInView(rect(1, 1, 3, 2), {8, 4}, {11, 3});
        assert(scaled.left == 1 && scaled.top == 0 && scaled.right == 5 && scaled.bottom == 2);
        const RECT corner = frameRectInView(rect(65534, 65534, 65535, 65535), {65535, 65535}, {40001, 40000});
        assert(corner.left == 40000 && corner.top == 39999 && corner.right == 40001 && corner.bottom == 40000);
        assert(frameRectInView(same, {}, {80, 40}).right == 0);
    }

    // clipDirtyRects: clamps to the frame, drops empties and out-of-frame rects.
    {
        const RECT input[] = {rect(-2, -1, 3, 2), rect(6, 3, 12, 9), rect(9, 9, 12, 12),
                              rect(2, 2, 2, 4)};
        const std::vector<RECT> clipped = clipDirtyRects(input, 4, 8, 4);
        assert(clipped.size() == 2);
        assert(clipped[0].left == 0 && clipped[0].top == 0 && clipped[0].right == 3
               && clipped[0].bottom == 2);
        assert(clipped[1].left == 6 && clipped[1].top == 3 && clipped[1].right == 8
               && clipped[1].bottom == 4);
        assert(clipDirtyRects(nullptr, 0, 8, 4).empty());
        assert(clipDirtyRects(input, 0, 8, 4).empty());
    }

    // copyDirtyRects: only the dirty region changes, the rest keeps old pixels.
    {
        FrameBuffer target = frame(8, 4, 32, 1);
        const FrameBuffer source = frame(8, 4, 32, 2);
        assert(copyDirtyRects(target, source, {rect(2, 1, 5, 3)}));
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 8; ++x) {
                const bool dirty = x >= 2 && x < 5 && y >= 1 && y < 3;
                assert(pixel(target, x, y) == (dirty ? 2 : 1));
            }
        }
        // Overlapping rects are idempotent; an empty list copies nothing.
        assert(copyDirtyRects(target, source, {rect(3, 2, 6, 4), rect(2, 1, 5, 3)}));
        assert(pixel(target, 5, 3) == 2);
        assert(pixel(target, 0, 0) == 1);
        assert(copyDirtyRects(target, source, {}));
        assert(pixel(target, 0, 0) == 1);
    }

    // copyDirtyRects: differing strides copy row by row, padding untouched.
    {
        FrameBuffer target = frame(8, 4, 40, 1);
        const FrameBuffer source = frame(8, 4, 32, 2);
        assert(copyDirtyRects(target, source, {rect(1, 0, 3, 4)}));
        for (int y = 0; y < 4; ++y) {
            assert(pixel(target, 0, y) == 1);
            assert(pixel(target, 1, y) == 2);
            assert(pixel(target, 2, y) == 2);
            assert(pixel(target, 3, y) == 1);
            assert(target.pixels[static_cast<std::size_t>(y) * 40 + 39] == 1);
        }
        FrameBuffer wrongSize = frame(4, 4, 16, 1);
        assert(!copyDirtyRects(wrongSize, source, {rect(0, 0, 4, 4)}));
    }

    // presentFrame: a size change resizes and fully copies.
    {
        FrameBuffer target = frame(8, 4, 32, 1);
        const FrameBuffer source = frame(16, 8, 64, 2);
        presentFrame(target, source, {fullFrameRect(16, 8)});
        assert(target.width == 16 && target.height == 8 && target.stride == 64);
        assert(std::all_of(target.pixels.begin(), target.pixels.end(),
                           [](std::uint8_t b) { return b == 2; }));
    }

    // presentFrame: same size, small rects copy partially; empty list copies fully.
    {
        FrameBuffer target = frame(8, 4, 32, 1);
        const FrameBuffer source = frame(8, 4, 32, 2);
        presentFrame(target, source, {rect(0, 0, 1, 1)});
        assert(pixel(target, 0, 0) == 2);
        assert(pixel(target, 1, 0) == 1);
        assert(pixel(target, 7, 3) == 1);
        presentFrame(target, source, {});
        assert(std::all_of(target.pixels.begin(), target.pixels.end(),
                           [](std::uint8_t b) { return b == 2; }));
    }

    // presentFrame: a differing stride still copies row by row, not flat.
    {
        FrameBuffer target = frame(8, 4, 40, 1);
        const FrameBuffer source = frame(8, 4, 32, 2);
        presentFrame(target, source, {});
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 8; ++x)
                assert(pixel(target, x, y) == 2);
            assert(target.pixels[static_cast<std::size_t>(y) * 40 + 39] == 1);
        }
    }

    // copyDirtyRectsFromRaw: raw FreeRDP-style source buffer, differing stride.
    {
        FrameBuffer target = frame(8, 4, 40, 1);
        const std::vector<std::uint8_t> raw(32 * 4, 2);
        assert(copyDirtyRectsFromRaw(target, raw.data(), 32, {rect(1, 0, 3, 4)}));
        for (int y = 0; y < 4; ++y) {
            assert(pixel(target, 0, y) == 1);
            assert(pixel(target, 1, y) == 2);
            assert(pixel(target, 2, y) == 2);
            assert(pixel(target, 3, y) == 1);
        }
        assert(!copyDirtyRectsFromRaw(target, nullptr, 32, {rect(0, 0, 1, 1)}));
        assert(!copyDirtyRectsFromRaw(target, raw.data(), 0, {rect(0, 0, 1, 1)}));
    }

    // expandDirtyRects: grows by the margin on every side, clipped to the
    // frame, so glyph fringe / old caret columns outside FreeRDP's invalid
    // region are copied and repainted instead of lingering as thin lines.
    {
        const std::vector<RECT> expanded = expandDirtyRects({rect(3, 1, 5, 3)}, 8, 4, 2);
        assert(expanded.size() == 1);
        assert(expanded[0].left == 1 && expanded[0].top == 0 && expanded[0].right == 7
               && expanded[0].bottom == 4);
        const std::vector<RECT> corner = expandDirtyRects({rect(0, 0, 1, 1)}, 8, 4, 2);
        assert(corner[0].left == 0 && corner[0].top == 0 && corner[0].right == 3
               && corner[0].bottom == 3);
        assert(expandDirtyRects({rect(3, 1, 5, 3)}, 8, 4, 0).front().left == 3);
        assert(expandDirtyRects({}, 8, 4, 2).empty());
    }

    // accumulateDirtyRects: batches append; past the cap it collapses to full frame.
    {
        std::vector<RECT> accumulated;
        accumulateDirtyRects(accumulated, {rect(0, 0, 2, 2)}, 8, 4);
        accumulateDirtyRects(accumulated, {rect(4, 0, 6, 2)}, 8, 4);
        assert(accumulated.size() == 2);
        // 2 + 127 appends = 129 > kMaxDirtyRects, so the last append collapses
        // the list to a single full-frame rect.
        for (std::size_t i = 0; i < kMaxDirtyRects - 1; ++i)
            accumulateDirtyRects(accumulated, {rect(0, 0, 1, 1)}, 8, 4);
        assert(accumulated.size() == 1);
        assert(accumulated.front().left == 0 && accumulated.front().top == 0
               && accumulated.front().right == 8 && accumulated.front().bottom == 4);
        // The collapse is not sticky: new batches accumulate again afterwards.
        accumulateDirtyRects(accumulated, {rect(0, 0, 1, 1)}, 8, 4);
        assert(accumulated.size() == 2);
    }
}
