#pragma once

#include "common/NativeTypes.h"
#include "common/rdp/RdpInputEventUtil.h"

// The RECT overload below needs windows.h on Windows (NativeTypes.h only
// shims RECT elsewhere); see RdpFrameDirtyCopy.h.
#ifdef _WIN32
#include <windows.h>
#endif

#include "common/rdp/RdpSessionViewBehavior.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>
#include <functional>
#include <memory>
#include <string>

#include <winpr/wtypes.h>

// The worker thread runs a FreeRdpBackend, not the object the UI holds. A
// connection that stop() had to abandon (a wedged freerdp_disconnect must not
// freeze the window) keeps running against its own backend and releases the
// freerdp context on its way out. The process object is reached only through a
// guarded owner pointer, never after that pointer was cleared.
class FreeRdpBackend;

class FreeRdpProcess
{
public:
    enum class State { Idle, Starting, Running, Finished };

    // Hand-over token: set by the worker once it has released the freerdp
    // context, so the UI side knows it no longer has to wait for it (nor free
    // it a second time).
    struct Abandoned
    {
        // Marked by the worker once it has let go of everything it holds.
        void markReleased()
        {
            {
                std::scoped_lock lock(mutex);
                released = true;
            }
            condition.notify_all();
        }

        // Blocks until markReleased() or the deadline; true when released.
        bool waitUntil(std::chrono::steady_clock::time_point deadline)
        {
            std::unique_lock lock(mutex);
            return condition.wait_until(lock, deadline, [this] { return released; });
        }

        std::mutex mutex;
        std::condition_variable condition;
        bool released = false;
    };

    struct ConnectionInfo
    {
        std::string codecName;
        std::uint32_t rtt = 0;
        bool rttAvailable = false;
    };

    FreeRdpProcess();
    ~FreeRdpProcess();

    void start(const std::wstring &host,
               int port,
               const std::wstring &username,
               const std::wstring &password,
               int width = 0,
               int height = 0,
               int connectTimeoutMs = 15000,
               bool consoleSession = false,
               int desktopScalePercent = 100);
    void stop();

    // UI thread only. Retire a closed tab after disconnecting its callbacks;
    // reconnect still uses stop() so two attempts cannot overlap. The stop
    // request itself (stopRequested + transport abort) is issued
    // synchronously before returning; only the grace wait, worker join and
    // clipboard detach run in the background, so a new attempt started right
    // after still cannot race an un-aborted predecessor.
    static void closeAsync(std::shared_ptr<FreeRdpProcess> process);
    static void waitForPendingCloses();

    State state() const;
    void setFrameVisible(bool visible);
    // No usable dirty rectangles means a full copy. A visibility restore
    // snapshots the existing generation, never a new server paint.
    void writeFrameFromContext(void *rdpContext, const RECT *dirtyRects = nullptr,
                               int dirtyRectCount = 0, bool restore = false);
    bool consumeFrameIfNewer(uint64_t &lastSeenGeneration, FrameBuffer &target,
                             rdp::session_view::FrameGateState &gate,
                             rdp::session_view::FrameArrivalDecision &decision,
                             std::vector<RECT> &damage);
    // Regions the pending frame differs in from what the UI last presented,
    // with the frame's size; read-only, so a view can invalidate exactly
    // those before consuming. False when nothing is pending.
    bool pendingFrameDamage(SizeI &frameSize, std::vector<RECT> &damage) const;
    SizeI desktopSize() const;
    CursorInfo cursor() const;

    // Callbacks may be invoked from the FreeRDP worker thread after start()
    // returns. Consumers must marshal to their own thread before touching
    // thread-affine UI objects. No UI-thread marshalling is performed here.
    void setStateChangedCallback(std::function<void(State)> callback);
    void setFrameUpdatedCallback(std::function<void()> callback);
    void setDesktopResizedCallback(std::function<void(const SizeI &)> callback);
    void setCursorUpdatedCallback(std::function<void()> callback);

    void sendFocusIn();
    void sendKey(const KeyIdentifier &key, bool down, bool wasDown = false);
    void sendKeyMessage(std::uint32_t message, std::uintptr_t wParam, std::intptr_t lParam);
    void sendMouseMove(PointI pos, SizeI viewSize);
    void sendMouseButton(MouseButton button, bool down, PointI pos, SizeI viewSize);
    void sendWheel(PointI angleDelta, PointI pos, SizeI viewSize);
    // size is physical pixels; desktopScalePercent is the local monitor
    // scale (125 for a 125% display) sent with the monitor layout.
    void requestResize(SizeI size, int desktopScalePercent = 100);
    void requestRefresh();

    ConnectionInfo connectionInfo() const;
    std::string lastDisconnectError() const;

    void updateStateFromBackend(State state);
    void updateCursorFromBackend(const CursorInfo &cursor);
    void resetCursorFromBackend();
    void attachClipboardChannel(void *channelContext);
    void detachClipboardChannel();

private:
    struct Private;

    // Runs one connection on its own thread. The worker owns the backend (and
    // with it the freerdp context) from the moment it starts: it releases both
    // on its way out, whatever stop() decided in the meantime.
    void runWorker(std::shared_ptr<FreeRdpBackend> backend);

    static void publishFromWorkerBackend(FreeRdpBackend &backend,
                                         State state, const std::string &error = {});
    static void applyPendingRequests(const std::shared_ptr<FreeRdpBackend> &backend);

    void publishFromWorker(FreeRdpBackend &backend, State state, const std::string &error = {});
    // Non-blocking first half of stop(): close frame delivery and signal the
    // worker to unwind. stop() remains the only path that waits, joins,
    // abandons and detaches the clipboard, and it tolerates having been
    // preceded by this call.
    void requestStop();
    void submit(std::function<void(void *, FreeRdpBackend &)> apply);
    void sendMousePointer(PointI pos, SizeI viewSize, std::uint16_t extraFlags, bool extended);
    std::unique_ptr<Private> m_d;
};
