#pragma once

#include "common/rdp/RdpFrameDirtyCopy.h"
#include "common/rdp/RdpSessionViewBehavior.h"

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

    lastSeenGeneration = generation;
    decision = frameArrivalDecision(gate);
    gate = decision.state;
    if (decision.renderFrame)
        presentFrame(displayed, pending, dirtyRects);
    return true;
}
}
