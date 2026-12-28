#undef NDEBUG
#include <cassert>
#include <algorithm>

#include "common/rdp/FrameBufferMemory.h"
#include "common/rdp/RdpFrameDelivery.h"

namespace
{
FrameBuffer frame(int width, int height, std::uint8_t value)
{
    FrameBuffer result;
    FrameBufferMemory::resize(result, width, height, width * 4,
                              static_cast<std::size_t>(width) * height * 4);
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
    FrameBuffer displayed = frame(8, 4, 1);
    FrameBuffer pending;
    std::uint64_t seen = 0;
    FrameGateState gate{true, 3, true, true};
    FrameArrivalDecision decision;
    assert(!consumeFrame(pending, 1, seen, displayed, gate, decision, {}));
    assert(seen == 0 && gate.remaining == 3);

    // The gate discards the first frames: the display is untouched, but the
    // generation is still consumed.
    pending = frame(8, 4, 2);
    auto *displayPixels = displayed.pixels.data();
    auto *pendingPixels = pending.pixels.data();
    assert(consumeFrame(pending, 1, seen, displayed, gate, decision, {rect(0, 0, 8, 4)}));
    assert(!decision.renderFrame && gate.remaining == 2);
    assert(displayed.pixels.data() == displayPixels && displayed.pixels.front() == 1);
    assert(pending.pixels.data() == pendingPixels);
    assert(!consumeFrame(pending, 1, seen, displayed, gate, decision, {rect(0, 0, 8, 4)}));
    assert(gate.remaining == 2);
    assert(consumeFrame(pending, 2, seen, displayed, gate, decision, {rect(0, 0, 8, 4)}));
    assert(!decision.renderFrame && gate.remaining == 1);
    assert(consumeFrame(pending, 3, seen, displayed, gate, decision, {rect(0, 0, 8, 4)}));
    assert(decision.renderFrame && decision.hideOverlay && decision.resolutionFrameProgress);
    assert(!gate.active && !gate.waitingForFirstContentFrame);
    // Copy semantics: each buffer keeps its own allocation, unlike the old swap.
    assert(displayed.pixels.data() == displayPixels && displayed.pixels.front() == 2);
    assert(pending.pixels.data() == pendingPixels);

    // Steady state: a small dirty rect updates only its region, and neither
    // allocation moves, including idle repaints of the same generation.
    pending = frame(8, 4, 3);
    displayPixels = displayed.pixels.data();
    pendingPixels = pending.pixels.data();
    assert(consumeFrame(pending, 4, seen, displayed, gate, decision, {rect(2, 1, 5, 3)}));
    assert(displayed.pixels.data() == displayPixels);
    assert(pending.pixels.data() == pendingPixels);
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 8; ++x) {
            const bool dirty = x >= 2 && x < 5 && y >= 1 && y < 3;
            assert(pixel(displayed, x, y) == (dirty ? 3 : 2));
        }
    }
    assert(!consumeFrame(pending, 4, seen, displayed, gate, decision, {rect(0, 0, 8, 4)}));

    // A generation the gate discarded still reaches the display through the
    // accumulated rects of the next presented generation.
    FrameBuffer stale = frame(8, 4, 4);
    gate = FrameGateState{true, 2, false, false};
    assert(consumeFrame(stale, 5, seen, displayed, gate, decision, {rect(0, 0, 4, 4)}));
    assert(!decision.renderFrame);
    assert(pixel(displayed, 0, 0) == 2);
    FrameBuffer fresh = frame(8, 4, 5);
    assert(consumeFrame(fresh, 6, seen, displayed, gate, decision,
                        {rect(0, 0, 4, 4), rect(4, 0, 8, 4)}));
    assert(decision.renderFrame);
    assert(pixel(displayed, 0, 0) == 5);
    assert(pixel(displayed, 7, 3) == 5);

    // A resize resizes the display and fully copies.
    FrameBuffer big = frame(16, 8, 6);
    assert(consumeFrame(big, 7, seen, displayed, gate, decision, {rect(0, 0, 16, 8)}));
    assert(displayed.width == 16 && displayed.height == 8);
    assert(std::all_of(displayed.pixels.begin(), displayed.pixels.end(),
                       [](std::uint8_t b) { return b == 6; }));

    gate = FrameGateState{true, 5, true, false};
    assert(consumeFrame(big, 10, seen, displayed, gate, decision, {}));
    assert(!decision.renderFrame && gate.remaining == 2);
    assert(!consumeFrame(big, 10, seen, displayed, gate, decision, {}));
    assert(gate.remaining == 2);
    assert(consumeFrame(big, 1000, seen, displayed, gate, decision, {}));
    assert(decision.renderFrame && decision.hideOverlay && !gate.active);

    FrameBufferMemory::release(pending);
    assert(pending.pixels.capacity() == 0 && !displayed.empty());
    assert(!consumeFrame(pending, 8, seen, displayed, gate, decision, {}));
}
