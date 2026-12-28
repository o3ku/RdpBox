#pragma once

#include <winpr/handle.h>
#include <winpr/synch.h>

// One event per connection, owned until the worker and all submitters let go.
// Signal and reset under the same mutex as the request queue.
class RdpWorkerWakeup
{
public:
    enum class Result { Network, Local, Timeout, Failed };

    RdpWorkerWakeup() = default;
    RdpWorkerWakeup(const RdpWorkerWakeup &) = delete;
    RdpWorkerWakeup &operator=(const RdpWorkerWakeup &) = delete;

    ~RdpWorkerWakeup()
    {
        if (m_event)
            CloseHandle(m_event);
    }

    void signal() const
    {
        if (m_event)
            SetEvent(m_event);
    }

    void reset() const
    {
        if (m_event)
            ResetEvent(m_event);
    }

    Result wait(HANDLE (&handles)[MAXIMUM_WAIT_OBJECTS], DWORD networkCount, bool retryFrame) const
    {
        if (!networkCount || networkCount > MAXIMUM_WAIT_OBJECTS)
            return Result::Failed;

        // Never take a slot away from FreeRDP. Keep short polling if the array
        // is full, event creation failed, or a missed paint still needs a retry.
        const bool canWake = m_event && networkCount < MAXIMUM_WAIT_OBJECTS;
        if (canWake)
            handles[networkCount] = m_event;
        const DWORD timeoutMs = canWake && !retryFrame ? 250 : 10;
        const DWORD result = WaitForMultipleObjects(networkCount + (canWake ? 1 : 0),
                                                    handles, FALSE, timeoutMs);
        if (result == WAIT_TIMEOUT)
            return Result::Timeout;
        if (result < WAIT_OBJECT_0 + networkCount)
            return Result::Network;
        if (canWake && result == WAIT_OBJECT_0 + networkCount)
            return Result::Local;
        return Result::Failed;
    }

private:
    const HANDLE m_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
};
