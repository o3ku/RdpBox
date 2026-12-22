#include <cassert>
#include <vector>

#include "mfcui/session/RdpProcessEventQueueBehavior.h"

namespace
{
struct PostedEvent
{
    enum class Kind
    {
        State,
        Frame,
        Cursor,
    };

    Kind kind = Kind::Frame;
    FreeRdpProcess::State state = FreeRdpProcess::State::Idle;
    std::uintptr_t generation = 0;
};

class FakeEventTarget final : public rdp::process_event_queue::EventTarget
{
public:
    bool canPost() const override
    {
        return alive;
    }

    void postStateChanged(FreeRdpProcess::State state, std::uintptr_t generation) override
    {
        events.push_back(PostedEvent{ PostedEvent::Kind::State, state, generation });
    }

    void postFrameUpdated(std::uintptr_t generation) override
    {
        events.push_back(PostedEvent{ PostedEvent::Kind::Frame, FreeRdpProcess::State::Idle, generation });
    }

    void postCursorUpdated(std::uintptr_t generation) override
    {
        events.push_back(PostedEvent{ PostedEvent::Kind::Cursor, FreeRdpProcess::State::Idle, generation });
    }


    bool alive = true;
    std::vector<PostedEvent> events;
};
}

int main()
{
    {
        FakeEventTarget target;

        assert(rdp::process_event_queue::postStateChanged(target, FreeRdpProcess::State::Running, 7));
        assert(rdp::process_event_queue::postFrameUpdated(target, 7));
        assert(rdp::process_event_queue::postCursorUpdated(target, 7));

        assert(target.events.size() == 3);
        assert(target.events[0].kind == PostedEvent::Kind::State);
        assert(target.events[0].state == FreeRdpProcess::State::Running);
        assert(target.events[0].generation == 7);
        assert(target.events[1].kind == PostedEvent::Kind::Frame);
        assert(target.events[1].generation == 7);
        assert(target.events[2].kind == PostedEvent::Kind::Cursor);
        assert(target.events[2].generation == 7);
    }

    {
        FakeEventTarget target;
        target.alive = false;

        assert(!rdp::process_event_queue::postStateChanged(target, FreeRdpProcess::State::Finished, 8));
        assert(!rdp::process_event_queue::postFrameUpdated(target, 8));
        assert(!rdp::process_event_queue::postCursorUpdated(target, 8));

        assert(target.events.empty());
    }

    {
        // A stale generation must never reach the UI: CRdpSessionView drops these via
        // RdpProcessEventBehavior, which is covered, but the queue itself has to forward the
        // generation untouched so that filter can work.
        FakeEventTarget target;

        assert(rdp::process_event_queue::postStateChanged(target, FreeRdpProcess::State::Running, 12));
        assert(rdp::process_event_queue::postFrameUpdated(target, 12));
        assert(rdp::process_event_queue::postCursorUpdated(target, 12));
        assert(target.events.size() == 3);
        for (const PostedEvent &event : target.events)
            assert(event.generation == 12);

    }

    return 0;
}
