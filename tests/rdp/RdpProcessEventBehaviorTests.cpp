#include <cassert>

#include "mfcui/session/RdpProcessEventBehavior.h"

int main()
{
    assert(rdp::process_event::isCurrentGeneration(2, 2));
    assert(!rdp::process_event::isCurrentGeneration(2, 1));

    assert(rdp::process_event::shouldHandleProcessEvent(7, 7));
    assert(!rdp::process_event::shouldHandleProcessEvent(7, 6));

    assert(rdp::process_event::shouldHandleFrameEvent(true, 7, 7));
    assert(!rdp::process_event::shouldHandleFrameEvent(false, 7, 7));
    assert(!rdp::process_event::shouldHandleFrameEvent(true, 7, 6));

    return 0;
}
