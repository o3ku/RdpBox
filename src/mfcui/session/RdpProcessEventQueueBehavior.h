#pragma once

#include "common/rdp/FreeRdpProcess.h"

#include <cstdint>

namespace rdp::process_event_queue
{
class EventTarget
{
public:
    virtual ~EventTarget() = default;

    virtual bool canPost() const = 0;
    virtual void postStateChanged(FreeRdpProcess::State state, std::uintptr_t generation) = 0;
    virtual void postFrameUpdated(std::uintptr_t generation) = 0;
    virtual void postCursorUpdated(std::uintptr_t generation) = 0;
};

bool postStateChanged(EventTarget &target, FreeRdpProcess::State state, std::uintptr_t generation);
bool postFrameUpdated(EventTarget &target, std::uintptr_t generation);
bool postCursorUpdated(EventTarget &target, std::uintptr_t generation);
}
