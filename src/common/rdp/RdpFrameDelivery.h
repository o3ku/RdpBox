#pragma once

#include "common/rdp/RdpFrameDirtyCopy.h"
#include "common/rdp/RdpSessionViewBehavior.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace rdp::session_view
{
// Caller owns both buffers and serializes access to the pending frame.
// dirtyRects lists the regions where pending differs from displayed, as
// accumulated since displayed was last updated; an empty list or a single
// full-frame rect presents the whole frame. A frame the gate discards leaves
// displayed untouched, and its regions stay in the accumulated list for the
// next presented frame.
inline bool consumeFrame(FrameBuffer &pending,
                         std::uint64_t generation,
                         std::uint64_t &lastSeenGeneration,
                         FrameBuffer &displayed,
                         FrameGateState &gate,
                         FrameArrivalDecision &decision,
                         const std::vector<RECT> &dirtyRects)
{
    if (generation == lastSeenGeneration || pending.empty())
        return false;

    // Coalesced paints (including a hidden tab) still count as real generations.
    // Only the latest can be presented; a replay of the same generation never counts.
    if (gate.active && gate.remaining > 1 && generation > lastSeenGeneration) {
        const auto skipped = generation - lastSeenGeneration - 1;
        gate.remaining -= static_cast<int>((std::min<std::uint64_t>)(skipped, gate.remaining - 1));
    }
    lastSeenGeneration = generation;
    decision = frameArrivalDecision(gate);
    gate = decision.state;
    if (decision.renderFrame)
        presentFrame(displayed, pending, dirtyRects);
    return true;
}
}
