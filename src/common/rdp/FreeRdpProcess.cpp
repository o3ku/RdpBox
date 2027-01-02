#include "FreeRdpProcess.h"

#include "common/Win32String.h"
#include "common/rdp/FrameBufferMemory.h"
#include "common/rdp/FrameRetentionPolicy.h"
#include "common/rdp/RdpDisplayScale.h"
#include "common/rdp/RdpFrameDelivery.h"
#include "common/rdp/RdpWorkerWakeup.h"
#include "common/rdp/OleThreadInitialization.h"
#include "common/rdp/RdpFrameDirtyCopy.h"
#include "common/rdp/FreeRdpProcessNative.h"
#include "common/rdp/RdpInputEventUtil.h"
#include "common/rdp/RdpSessionViewBehavior.h"
#include "RdpClipboardBridge.h"
#include "common/AppPaths.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <future>
#include <memory>
#include <mutex>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

#include <freerdp/autodetect.h>
#include <freerdp/client/cliprdr.h>
#include <freerdp/codecs.h>
#include <freerdp/constants.h>
#include <freerdp/input.h>
#include <freerdp/settings_types.h>
#include <freerdp/update.h>

#ifdef _WIN32
#include <windows.h>
#else
// winpr provides the Win32 synchronization surface (CreateEventW, Sleep,
// WaitForMultipleObjects, DWORD...) on POSIX.
#include <winpr/winpr.h>
#include <netdb.h>
#include <cstdio>
#endif

namespace
{
std::vector<std::future<void>> pendingCloses;

// One line per session lifecycle event, machine-local so a synced portable
// folder never conflicts on it. Silent on failure: diagnostics must not be
// able to take a session down.
void sessionLog(const std::string &message)
{
    const std::wstring logPath = AppPaths::sessionLogFilePath();
    if (logPath.empty())
        return;

    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm tmValue = {};
#ifdef _WIN32
    localtime_s(&tmValue, &seconds);
#else
    localtime_r(&seconds, &tmValue);
#endif
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  now.time_since_epoch()).count() % 1000;

    char line[640] = {};
    std::snprintf(line, sizeof(line), "%04d-%02d-%02d %02d:%02d:%02d.%03d %s\n",
                  tmValue.tm_year + 1900, tmValue.tm_mon + 1, tmValue.tm_mday,
                  tmValue.tm_hour, tmValue.tm_min, tmValue.tm_sec,
                  static_cast<int>(milliseconds), message.c_str());
    AppPaths::appendFileContent(logPath, line);
}

constexpr bool missingHostName(std::string_view host, int error)
{
    // A negative DNS answer is final for a name, not for a literal IP during resume.
    if (host.find(':') != host.npos || host.find_first_not_of("0123456789.") == host.npos)
        return false;
#ifdef EAI_NODATA
    if (error == EAI_NODATA)
        return true;
#endif
    return error == EAI_NONAME;
}

static_assert(missingHostName("no-host.invalid", EAI_NONAME));
static_assert(!missingHostName("rdp.local", EAI_AGAIN));
static_assert(!missingHostName("192.0.2.1", EAI_NONAME));
static_assert(!missingHostName("fe80::1%3", EAI_NONAME));

// FreeRDP resolves the host twice before connecting (a resolvability pre-check
// plus the real resolve) and aborts the whole connection on a single
// getaddrinfo failure, reporting "DNS host name was not found" even for
// numeric IPs when the Windows resolver stalls transiently (sleep/resume,
// adapter switch). Gate the connection on our own bounded retry instead.
int resolveWithRetry(const char *host, UINT32 port)
{
    char portStr[16] = {};
    std::snprintf(portStr, sizeof(portStr), "%u", static_cast<unsigned>(port));
    addrinfo hints = {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    int lastError = 0;
    for (int attempt = 0; attempt < 8; ++attempt) {
        addrinfo *result = nullptr;
        const int rc = ::getaddrinfo(host, portStr, &hints, &result);
        if (rc == 0) {
            ::freeaddrinfo(result);
            return 0;
        }
        lastError = rc;
        if (missingHostName(host, rc))
            break;
        if (attempt + 1 < 8)
            ::Sleep(300);
    }
    return lastError;
}
}

// One connection attempt, owned by its worker. Everything a worker that
// outlives the process can still touch lives here: the freerdp context, the
// input queue. The owning process reads it through
// the mutex and the state it publishes through publishFromWorker().
class FreeRdpBackend
{
public:
    FreeRdpBackend(FreeRdpProcess *owner, rdpContext *context)
        : alive(std::make_shared<FreeRdpProcess::Abandoned>())
        , m_owner(owner)
        , m_context(context)
    {
    }

    FreeRdpProcess *owner() const { return m_owner.load(); }

    // Called by the process once it gives up on this worker: from then on the
    // worker publishes nothing and never reaches back into the process.
    void abandon()
    {
        std::scoped_lock lock(publishMutex);
        m_owner.store(nullptr);
    }

    // The worker takes the session from here: it is the one who ends up
    // releasing the context.
    void claim(FreeRdpProcess *owner) { m_owner.store(owner); }

    // The worker is done with the process. The context is released before
    // this, so no path from the worker can still reach `owner`.
    void release() { m_owner.store(nullptr); }

    rdpContext *context() const
    {
        std::scoped_lock lock(mutex);
        return m_context;
    }

    // Called by the process before it aborts, so the abort is ordered against
    // whatever the worker is doing with the same context.
    rdpContext *lockedContext(std::unique_lock<std::mutex> &lock) const
    {
        lock = std::unique_lock<std::mutex>(mutex);
        return m_context;
    }

    // Releases the freerdp context exactly once, whichever side gets here
    // first: the worker in its own unwinding, or stop() when the worker
    // reported that it let go. A null context means someone already did.
    void freeContext()
    {
        rdpContext *owned = nullptr;
        {
            std::scoped_lock lock(mutex);
            owned = std::exchange(m_context, nullptr);
            stopRequested = true;
            appliers.clear();

            // Detach the callbacks before the context unwinds; the worker keeps
            // its own state from here on. Under the mutex so it cannot race
            // the owner clearing stop() does on the abandon path.
            if (owned) {
                if (NativeRdpContext *nativeContext = toNativeContext(owned))
                    nativeContext->owner = nullptr;
            }
        }

        if (!owned)
            return;

        freerdp_client_stop(owned);
        freerdp_client_context_free(owned);
    }

    // Serializes the worker's owner lookup and use against a timed-out stop.
    std::mutex publishMutex;
    // Guarded by `mutex`: read and set together with the context while the
    // worker is still applying queued requests through it.
    bool stopRequested = false;
    // Whether this attempt ever got a handshake through. stop() waits for such
    // a session: it holds a real connection that has to be torn down properly,
    // not an attempt that already failed.
    std::atomic_bool everConnected{false};
    // "host:port" for the session log, set before the worker starts so the
    // connected/abandoned lines can name the attempt they belong to.
    std::string hostLabel;
    // Cleared by the worker once it has released everything it holds.
    std::shared_ptr<FreeRdpProcess::Abandoned> alive;

    // Last desktop size the worker published; input mapping runs on the worker
    // thread and must use the size its own frame came from.
    SizeI desktopSize;
    // Set (under `mutex`) once the worker enters its own teardown. From that
    // moment the context is touched by the worker thread only: freerdp's abort
    // path writes to the transport, so a second caller from the UI thread races
    // the worker's freerdp_disconnect()/transport_free().
    bool teardownArmed = false;
    // Guarded by `mutex`: the external transport abort is issued exactly once, by
    // whichever of requestStop() / stop() gets there first.
    bool abortRequested = false;

    // Requests from the UI thread, applied by the worker on its own thread.
    // Each entry closes over what it needs, so the queue holds no pointers
    // beyond the context the worker already owns.
    struct Applier
    {
        rdpContext *context;
        std::function<void(void *, FreeRdpBackend &)> apply;
    };
    mutable std::mutex mutex;
    std::vector<Applier> appliers;
    RdpWorkerWakeup wakeup;

private:
    std::atomic<FreeRdpProcess *> m_owner;
    // Written under `mutex` and dropped by freeContext(), so a process that
    // stops before its worker starts still frees the context exactly once.
    rdpContext *m_context;
};

struct FreeRdpProcess::Private
{
    // The freerdp context is not held here: it belongs to the worker's
    // FreeRdpBackend from start() on, so stop() can never free a context the
    // worker is still using.
    std::shared_ptr<FreeRdpBackend> backend;
    // Joined (or detached) by stop(); stop() is also called from start(), so
    // a start/stop cycle never leaves a thread behind.
    std::thread worker;
    mutable std::mutex mutex;
    FrameBuffer frame;
    bool framesClosed = false;
    bool frameVisible = true;
    uint64_t frameGeneration = 0;
    // Regions where frame differs from what the UI last presented, as of
    // frameDisplayedGeneration. The writer resets the list whenever the UI
    // has caught up; the UI takes the list only on a successful presentation.
    std::vector<RECT> frameDirtyRects;
    std::uint64_t frameDisplayedGeneration = 0;
    // The view released its displayed frame when the pane hid (see
    // FrameRetentionPolicy.h), so becoming visible owes it a restore
    // snapshot even when no paint arrived while hidden. Cleared when a
    // snapshot is taken, a frame is presented, or the session ends.
    bool displayedFrameReleased = false;
    SizeI desktopSize;
    CursorInfo cursor;
    bool hasFirstFrame = false;
    std::unique_ptr<RdpClipboardBridge> clipboard;
    // The clipboard channel is attached on the worker thread and detached by
    // stop(), possibly after the session was abandoned.
    std::mutex clipboardMutex;
    State state = State::Idle;
    std::string lastDisconnectError;

    std::function<void(State)> stateChanged;
    std::function<void()> frameUpdated;
    std::function<void(const SizeI &)> desktopResized;
    std::function<void()> cursorUpdated;

    // The worker copies callbacks before posting. Closing a tab waits only for
    // an in-flight post, not for network teardown. Never hold mutex here.
    std::mutex postMutex;
    bool retired = false;

    template<typename Callback, typename... Args>
    void post(const Callback &callback, const Args &...args)
    {
        if (!callback)
            return;
        std::scoped_lock lock(postMutex);
        if (!retired)
            callback(args...);
    }
};

FreeRdpProcess::FreeRdpProcess()
    : m_d(std::make_unique<Private>())
{
    m_d->cursor = defaultCursorInfo();
}

FreeRdpProcess::~FreeRdpProcess()
{
    stop();

    std::scoped_lock lock(m_d->mutex);
    destroyCursorInfo(m_d->cursor);
}

void FreeRdpProcess::start(const std::wstring &host,
                           int port,
                           const std::wstring &username,
                           const std::wstring &password,
                           int width,
                           int height,
                           int connectTimeoutMs,
                           bool consoleSession,
                           int desktopScalePercent)
{
    stop();

    RDP_CLIENT_ENTRY_POINTS entryPoints = {};
    entryPoints.Size = sizeof(entryPoints);
    entryPoints.Version = RDP_CLIENT_INTERFACE_VERSION;
    entryPoints.GlobalInit = nativefreerdp_global_init;
    entryPoints.GlobalUninit = nativefreerdp_global_uninit;
    entryPoints.ContextSize = sizeof(NativeRdpContext);
    entryPoints.ClientNew = nativefreerdp_client_new;
    entryPoints.ClientFree = nativefreerdp_client_free;
    entryPoints.ClientStart = nativefreerdp_client_start;
    entryPoints.ClientStop = nativefreerdp_client_stop;

    rdpContext *context = freerdp_client_context_new(&entryPoints);
    if (!context) {
        updateStateFromBackend(State::Finished);
        return;
    }

    NativeRdpContext *nativeContext = toNativeContext(context);
    // `locked` is the callback route's gate: every freerdp callback into this
    // object takes it, and stop() takes it to cut the route when a worker is
    // abandoned. Leaving it null makes every callback a silent no-op.
    nativeContext->locked = std::make_shared<NativeRdpContext::InvokeLock>();
    nativeContext->owner = this;

    rdpSettings *settings = context->settings;
    const SizeI desktopSize = rdp::session_view::clampedDesktopSize(SizeI{width, height});
    const UINT32 desktopWidth = static_cast<UINT32>(desktopSize.width);
    const UINT32 desktopHeight = static_cast<UINT32>(desktopSize.height);
    const std::string hostUtf8 = utf8FromWide(host);
    const std::string usernameUtf8 = utf8FromWide(username);
    const std::string passwordUtf8 = utf8FromWide(password);
    const UINT32 serverPort = static_cast<UINT32>(std::clamp(port, 1, 65535));
    const rdp::display_scale::DisplayScaleFactors scaleFactors =
        rdp::display_scale::displayScaleFactors(desktopScalePercent);

    const bool configured =
        freerdp_settings_set_string(settings, FreeRDP_ServerHostname, hostUtf8.c_str()) &&
        freerdp_settings_set_uint32(settings, FreeRDP_ServerPort, serverPort) &&
        freerdp_settings_set_string(settings, FreeRDP_Username, usernameUtf8.c_str()) &&
        freerdp_settings_set_string(settings, FreeRDP_Password, passwordUtf8.c_str()) &&
        freerdp_settings_set_uint32(settings, FreeRDP_DesktopWidth, desktopWidth) &&
        freerdp_settings_set_uint32(settings, FreeRDP_DesktopHeight, desktopHeight) &&
        freerdp_settings_set_uint32(settings, FreeRDP_DesktopScaleFactor,
                                    static_cast<UINT32>(scaleFactors.desktopPercent)) &&
        freerdp_settings_set_uint32(settings, FreeRDP_DeviceScaleFactor,
                                    static_cast<UINT32>(scaleFactors.devicePercent)) &&
        freerdp_settings_set_uint32(settings, FreeRDP_ColorDepth, 32) &&
        // Deliberate posture: server certificates are not verified and there
        // is no prompt. RdpBox targets known hosts on trusted networks; a
        // DOMAIN\user username still carries the logon domain.
        freerdp_settings_set_bool(settings, FreeRDP_IgnoreCertificate, TRUE) &&
        freerdp_settings_set_bool(settings, FreeRDP_SoftwareGdi, TRUE) &&
        freerdp_settings_set_bool(settings, FreeRDP_DynamicResolutionUpdate, TRUE) &&
        freerdp_settings_set_bool(settings, FreeRDP_SupportDisplayControl, TRUE) &&
        // FreeRDP's default (9000) is also the cap on waiting for Demand Active: a
        // Windows client host that must first disconnect the user's other session
        // (mstsc left open) takes longer than that and reports an activation timeout.
        freerdp_settings_set_uint32(settings, FreeRDP_TcpAckTimeout, 20000) &&
        // Explicit TCP connect budget (FreeRDP default is 15 s): the caller
        // shortens it for fallback candidates so a dead address does not
        // stall the chain. Clamp so a bad value cannot disable the timeout.
        freerdp_settings_set_uint32(settings, FreeRDP_TcpConnectTimeout,
                                    static_cast<UINT32>(std::clamp(connectTimeoutMs, 1000, 60000))) &&
        // Console/admin session (mstsc /admin): FreeRDP_ConsoleSession is
        // what /admin and /console set, and what .rdp administrative
        // session maps to. Session-level only; never persisted.
        freerdp_settings_set_bool(settings, FreeRDP_ConsoleSession, consoleSession ? TRUE : FALSE) &&
        // Nothing reconnects on its own: FreeRDP's auto-reconnect (ARC
        // cookie) must stay off explicitly, not just by default, so a
        // dropped session can never log on a second time behind the UI
        // and force-disconnect whoever holds the single session now.
        freerdp_settings_set_bool(settings, FreeRDP_AutoReconnectionEnabled, FALSE) &&
        freerdp_settings_set_bool(settings, FreeRDP_RedirectClipboard, TRUE);

    if (configured) {
        freerdp_settings_set_bool(settings, FreeRDP_NSCodec, TRUE);
        freerdp_settings_set_bool(settings, FreeRDP_RemoteFxCodec, TRUE);
        freerdp_settings_set_bool(settings, FreeRDP_JpegCodec, TRUE);
        freerdp_settings_set_uint32(settings, FreeRDP_JpegQuality, 75);
        freerdp_settings_set_bool(settings, FreeRDP_GfxH264, TRUE);
        freerdp_settings_set_bool(settings, FreeRDP_GfxAVC444, TRUE);
        freerdp_settings_set_bool(settings, FreeRDP_GfxAVC444v2, TRUE);
        freerdp_settings_set_bool(settings, FreeRDP_SupportGraphicsPipeline, TRUE);
        freerdp_settings_set_bool(settings, FreeRDP_NetworkAutoDetect, TRUE);
    }

    if (!configured || freerdp_client_start(context) != 0) {
        freerdp_client_context_free(context);
        updateStateFromBackend(State::Finished);
        return;
    }

    CursorInfo oldCursor;
    {
        std::scoped_lock lock(m_d->mutex);
        oldCursor = std::exchange(m_d->cursor, defaultCursorInfo());
        FrameBufferMemory::release(m_d->frame);
        m_d->frameDirtyRects.clear();
        m_d->frameDisplayedGeneration = 0;
        m_d->displayedFrameReleased = false;
        m_d->framesClosed = false;
        m_d->desktopSize = SizeI{static_cast<int>(desktopWidth), static_cast<int>(desktopHeight)};
        m_d->hasFirstFrame = false;
    }
    destroyCursorInfo(oldCursor);

    // Publish Starting before the worker exists: an attempt that fails fast
    // (refused port) can publish Finished microseconds after the thread is
    // created, and publishing Starting after that regressed the process state
    // to Starting forever - the click-to-reconnect path checks for Finished
    // and went dead until the tab was closed.
    updateStateFromBackend(State::Starting);
    // The worker may publish a state change before this call returns (a
    // refused connection reports Finished immediately). It only reaches this
    // object while `owner` is set, and that cannot happen before the last
    // statement below, so the caller's reference is enough: nothing here
    // ref-counts the process itself.
    //
    // Last chance to give up: from here on the context belongs to the worker,
    // which releases it exactly once whether or not a stop() races this call.
    std::shared_ptr<FreeRdpBackend> backend = std::make_shared<FreeRdpBackend>(this, context);
    backend->hostLabel = hostUtf8 + ":" + std::to_string(serverPort);
    {
        std::scoped_lock lock(m_d->mutex);
        backend->desktopSize = m_d->desktopSize;
        m_d->backend = backend;
    }

    std::thread worker(&FreeRdpProcess::runWorker, this, backend);
    {
        std::scoped_lock lock(m_d->mutex);
        m_d->worker = std::move(worker);
    }

    {
        char summary[256] = {};
        std::snprintf(summary, sizeof(summary), "session start %s:%u desktop=%ux%u scale=%d%%",
                      hostUtf8.c_str(), static_cast<unsigned>(serverPort),
                      static_cast<unsigned>(desktopWidth), static_cast<unsigned>(desktopHeight),
                      scaleFactors.desktopPercent);
        sessionLog(summary);
    }
}

void FreeRdpProcess::runWorker(std::shared_ptr<FreeRdpBackend> backend)
{
    // The cliprdr callbacks run on this thread and call OleGetClipboard for
    // local-to-remote file paste; OLE must be initialized on the calling
    // thread, and FreeRDP does not do it for embedders. Declared before the
    // guard below so the context (and its channels) unwind first and
    // OleUninitialize runs last, on every exit path including an abandoned
    // worker outliving stop().
    rdp::OleThreadInitialization oleInitialization;

    std::shared_ptr<FreeRdpProcess::Abandoned> aliveFlag = backend->alive;

    // The freerdp context is released here, exactly once, on the thread that
    // was using it: stop() hands the session over instead of freeing it
    // behind our back, and by the time this runs stop() may already be gone.
    struct Guard
    {
        std::shared_ptr<FreeRdpBackend> backend;
        std::shared_ptr<FreeRdpProcess::Abandoned> alive;

        ~Guard()
        {
            // Stop the channels before the context goes: they are torn down
            // here, on the worker thread, not from a stop() that gave up.
            // Teardown arming (again) covers the early-return paths that never
            // reached the main teardown block below.
            {
                std::scoped_lock lock(backend->mutex);
                backend->teardownArmed = true;
            }
            if (rdpContext *owned = backend->context()) {
                if (owned->instance)
                    freerdp_disconnect(owned->instance);
                backend->freeContext();
            }
            // Cleared last: only now may the owner destroy itself, with
            // every path back to the process already closed.
            backend->release();
            alive->markReleased();
        }
    } guard{backend, aliveFlag};

    rdpContext *context = backend->context();
    if (!context || !context->instance) {
        FreeRdpProcess::publishFromWorkerBackend(*backend, FreeRdpProcess::State::Finished);
        return;
    }

    // Take the session over. It was handed out before this thread existed, so
    // the process may have stopped it already: then the guard releases
    // everything and nothing is published.
    {
        std::scoped_lock lock(backend->mutex);
        if (backend->stopRequested)
            return;
        // Re-arm the callback route for this connection; stop() clears it on
        // the abandon path, which only covers the window before this point.
        if (NativeRdpContext *nativeContext = toNativeContext(context)) {
            nativeContext->owner = this;
        }
        backend->claim(this);
    }

    freerdp *instance = context->instance;

    const char *host = freerdp_settings_get_string(context->settings, FreeRDP_ServerHostname);
    const UINT32 port = freerdp_settings_get_uint32(context->settings, FreeRDP_ServerPort);
    const int resolveError = host ? resolveWithRetry(host, port) : 0;
    if (resolveError != 0) {
        char message[160] = {};
        std::snprintf(message, sizeof(message), "Could not resolve %.64s (resolver error %d).",
                      host, resolveError);
        FreeRdpProcess::publishFromWorkerBackend(*backend, FreeRdpProcess::State::Finished, message);
        return;
    }

    {
        std::scoped_lock lock(backend->mutex);
        if (backend->stopRequested)
            return; // the tab closed while the resolver was blocked
    }
    const BOOL connected = freerdp_connect(instance);
    // A handshake that got this far has a session worth waiting for, whether or
    // not it ever publishes a frame: stop() uses this to tell a session that has
    // to be torn down from an attempt that failed and has nothing to release.
    if (connected)
        backend->everConnected.store(true);
    {
        // The logon completing after stop() gave up on this attempt is the
        // one invisible second logon: it can force-disconnect the attempt
        // that replaced it on a single-session host, then unwinds itself.
        // Name it in the log so that sequence is recognisable after the fact.
        std::scoped_lock lock(backend->mutex);
        if (connected && backend->stopRequested)
            sessionLog("session connect completed after stop requested " + backend->hostLabel
                       + " (abandoned attempt may have taken over the session)");
    }

    // Every path out of the loop names itself here; the generic freerdp
    // "connection was cancelled" text hides which of these fired.
    const char *breakReason = connected ? "" : "connect-failed";

    if (connected) {
        for (;;) {
            bool stopRequested = false;
            {
                std::scoped_lock lock(backend->mutex);
                stopRequested = backend->stopRequested;
            }
            if (stopRequested) {
                // Key releases queued just before stop() must still reach the
                // host, or the session is left with modifiers held down.
                applyPendingRequests(backend);
                breakReason = "stop-requested";
                break;
            }
            if (freerdp_shall_disconnect_context(context)) {
                breakReason = "server-requested-disconnect";
                break;
            }

            HANDLE handles[MAXIMUM_WAIT_OBJECTS] = {};
            const DWORD handleCount = freerdp_get_event_handles(context, handles, MAXIMUM_WAIT_OBJECTS);
            if (handleCount == 0) {
                breakReason = "get-event-handles-empty";
                break;
            }

            const auto *native = toNativeContext(context);
            const bool retryFrame = native->restoreFrame || native->frameCopyMissed.load(std::memory_order_acquire);
            const auto result = backend->wakeup.wait(handles, handleCount, retryFrame);
            if (result == RdpWorkerWakeup::Result::Failed) {
                breakReason = "wait-failed";
                break;
            }
            if (result == RdpWorkerWakeup::Result::Network && !freerdp_check_event_handles(context)) {
                breakReason = "check-event-handles-false";
                break;
            }

            applyPendingRequests(backend);
            nativefreerdp_retry_missed_frame(context);
        }
    }

    // From here on the context belongs to this thread alone: the abort path
    // writes to the transport, so stop() must not touch it once teardown is
    // armed (see FreeRdpBackend::teardownArmed).
    {
        std::scoped_lock lock(backend->mutex);
        backend->teardownArmed = true;
    }

    freerdp_abort_connect_context(context);
    freerdp_disconnect(instance);

    std::string lastErrorText;
    const UINT32 lastError = freerdp_get_last_error(context);
    if (lastError != FREERDP_ERROR_SUCCESS) {
        const char *errorStr = freerdp_get_last_error_string(lastError);
        if (errorStr && *errorStr)
            lastErrorText = errorStr;
    }
#ifdef _WIN32
    const unsigned long wsaError = static_cast<unsigned long>(::WSAGetLastError());
    const unsigned long lastSystemError = static_cast<unsigned long>(::GetLastError());
#else
    const unsigned long wsaError = 0;
    const unsigned long lastSystemError = 0;
#endif
    {
        char summary[512] = {};
        std::snprintf(summary, sizeof(summary),
                      "session end %s:%u reason=%s lastError=0x%08X wsagle=%lu gle=%lu text=%.200s",
                      host ? host : "?", static_cast<unsigned>(port), breakReason,
                      static_cast<unsigned>(lastError), wsaError, lastSystemError,
                      lastErrorText.c_str());
        sessionLog(summary);
    }
    FreeRdpProcess::publishFromWorkerBackend(*backend, FreeRdpProcess::State::Finished, lastErrorText);
}

void FreeRdpProcess::applyPendingRequests(const std::shared_ptr<FreeRdpBackend> &backend)
{
    std::vector<FreeRdpBackend::Applier> pending;
    {
        std::scoped_lock lock(backend->mutex);
        if (backend->appliers.empty())
            return;
        pending.swap(backend->appliers);
        backend->wakeup.reset();
    }

    for (auto &request : pending) {
        if (!request.context || !request.apply)
            continue;
        request.apply(request.context, *backend);
    }
}

namespace
{
// Order the abort against the worker's own use of the context: the same lock
// guards the pointer freeContext() clears and the teardownArmed flag the
// worker sets before disconnecting. Abort writes to the transport, so once
// teardown is armed a second abort from here would race the worker's
// transport_free(); abortRequested keeps it to exactly one call across
// requestStop() and the stop() that follows it.
void signalBackendStop(const std::shared_ptr<FreeRdpBackend> &backend)
{
    std::unique_lock<std::mutex> lock;
    rdpContext *context = backend->lockedContext(lock);
    backend->stopRequested = true;
    backend->wakeup.signal();
    if (context && !backend->teardownArmed && !backend->abortRequested) {
        backend->abortRequested = true;
        freerdp_abort_connect_context(context);
    }
}
}

void FreeRdpProcess::requestStop()
{
    std::shared_ptr<FreeRdpBackend> backend;
    {
        std::scoped_lock lock(m_d->mutex);
        m_d->framesClosed = true;
        FrameBufferMemory::release(m_d->frame);
        backend = m_d->backend;
    }

    if (backend)
        signalBackendStop(backend);
}

void FreeRdpProcess::closeAsync(std::shared_ptr<FreeRdpProcess> process)
{
    if (!process)
        return;

    {
        std::scoped_lock lock(process->m_d->postMutex);
        process->m_d->retired = true;
    }

    // Signal the worker now, on the caller's thread: the background stop()
    // below may not be scheduled for a while, and until it runs the attempt
    // would keep connecting - a logon completing in that window is the
    // disconnected-by-other hazard for whatever replaces this tab.
    process->requestStop();

    if (!process->m_d->worker.joinable())
        return;
    std::erase_if(pendingCloses, [](const std::future<void> &close) {
        return close.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    });
    try {
        pendingCloses.push_back(std::async(std::launch::async, [process]() mutable {
            process->stop();
            process.reset();
        }));
    } catch (const std::system_error &) {
        // Out of threads: keep the normal synchronous cleanup guarantee.
        process->stop();
    }
}

void FreeRdpProcess::waitForPendingCloses()
{
    for (auto &close : pendingCloses)
        close.wait();
    pendingCloses.clear();
}

void FreeRdpProcess::stop()
{
    std::shared_ptr<FreeRdpBackend> backend;
    std::thread worker;
    bool sessionAbandoned = false;
    {
        std::scoped_lock lock(m_d->mutex);
        m_d->framesClosed = true;
        FrameBufferMemory::release(m_d->frame);
        backend = std::exchange(m_d->backend, nullptr);
        worker = std::move(m_d->worker);
    }

    if (backend) {
        signalBackendStop(backend);

        // The worker honours stopRequested within one event wait, unless
        // freerdp_disconnect() itself wedges (hung server, half-open TCP).
        // Closing tabs wait off the UI thread; reconnect and resume still
        // need this attempt to finish before the next one starts.
        //
        // A session that came up gets the full grace: it holds a connection
        // that has to be given back properly, and abandoning it leaks the
        // context. An attempt that never handshook has nothing to give back,
        // so it is let go at once - the wait exists for the session, not for
        // the thread.
        using namespace std::chrono_literals;
        constexpr auto kStopGrace = 20s;
        constexpr auto kNoSessionGrace = 100ms;
        const auto grace = backend->everConnected.load() ? kStopGrace : kNoSessionGrace;
        // One blocking wait on the worker's release signal, no polling.
        const bool released = backend->alive->waitUntil(std::chrono::steady_clock::now() + grace);

        if (released) {
            // It let go and released the context itself, so the thread is on
            // its last few instructions; join it so a start/stop cycle cannot
            // pile threads up.
            if (worker.joinable()) {
                worker.join();
            } else {
                // No thread to wait for (start() failed, or the worker was
                // already detached): release what it never got to.
                backend->freeContext();
                backend->abandon();
            }
        } else {
            // It still owns the context. Hand the session over: the worker
            // keeps publishing into its own object and releases the freerdp
            // context when it finally unwinds. Leaking one dead session beats
            // freezing the window or freeing memory a live thread still uses.
            sessionLog("session teardown: worker still running after its grace; abandoning it "
                       + backend->hostLabel);
            std::fprintf(stderr, "RdpBox: FreeRDP worker still running after %lldms grace; "
                                 "abandoning this session.\n",
                         static_cast<long long>(grace / 1ms));
            backend->abandon();

            // Close the last path back: the worker outlives this object, so
            // its callbacks must stop reaching it before stop() returns. The
            // context stays alive while the backend mutex is held, and the
            // lock waits out a callback that is already inside.
            {
                std::unique_lock<std::mutex> lock;
                if (rdpContext *context = backend->lockedContext(lock))
                    nativefreerdp_detach_owner(toNativeContext(context));
            }

            if (worker.joinable())
                worker.detach();

            // The clipboard context stays reachable until the detached
            // worker is done with it: detaching here would free memory the
            // worker is still posting frames through.
            sessionAbandoned = true;
        }
    } else if (worker.joinable()) {
        worker.join();
    }

    CursorInfo oldCursor;
    {
        std::scoped_lock lock(m_d->mutex);
        oldCursor = std::exchange(m_d->cursor, defaultCursorInfo());
        FrameBufferMemory::release(m_d->frame);
        m_d->desktopSize = {};
        m_d->hasFirstFrame = false;
        m_d->frameGeneration = 0;
        m_d->displayedFrameReleased = false;
    }
    destroyCursorInfo(oldCursor);

    {
        std::lock_guard<std::mutex> lock(m_d->clipboardMutex);
        // Abandoned workers still post through the clipboard context, so it
        // is parked instead of detached: callbacks are cut, but the context
        // (and the bounded leak it shares with the wedged freerdp instance)
        // stays alive. Reconnecting to the same host creates a new view.
        if (m_d->clipboard) {
            if (sessionAbandoned)
                m_d->clipboard->park();
            else
                m_d->clipboard->detach();
        }
    }
}

void FreeRdpProcess::publishFromWorkerBackend(FreeRdpBackend &backend,
                                             State state,
                                             const std::string &lastError)
{
    std::scoped_lock lock(backend.publishMutex);
    if (FreeRdpProcess *owner = backend.owner())
        owner->publishFromWorker(backend, state, lastError);
}

void FreeRdpProcess::publishFromWorker(FreeRdpBackend &backend, State state, const std::string &lastError)
{
    if (state == State::Running)
        backend.everConnected.store(true);
    std::function<void(State)> callback;
    {
        std::scoped_lock lock(m_d->mutex);
        if (state == State::Finished) {
            m_d->framesClosed = true;
            m_d->displayedFrameReleased = false;
            FrameBufferMemory::release(m_d->frame);
        }
        if (!lastError.empty())
            m_d->lastDisconnectError = lastError;
        if (m_d->state == state)
            return;
        m_d->state = state;
        callback = m_d->stateChanged;
    }

    // PostConnect reached: this attempt holds the session and the address
    // sequence is over. Logging the transition separates "failed before
    // logon, fell back" from "came up, then was disconnected" in the log.
    if (state == State::Running)
        sessionLog("session connected " + backend.hostLabel);

    m_d->post(callback, state);
}

FreeRdpProcess::State FreeRdpProcess::state() const
{
    std::scoped_lock lock(m_d->mutex);
    return m_d->state;
}

std::string FreeRdpProcess::lastDisconnectError() const
{
    std::scoped_lock lock(m_d->mutex);
    return m_d->lastDisconnectError;
}

bool FreeRdpProcess::consumeFrameIfNewer(uint64_t &lastSeenGeneration, FrameBuffer &target,
                                       rdp::session_view::FrameGateState &gate,
                                       rdp::session_view::FrameArrivalDecision &decision,
                                       std::vector<RECT> &damage)
{
    std::scoped_lock lock(m_d->mutex);
    if (m_d->framesClosed)
        return false;
    const bool newer = rdp::session_view::consumeFrame(m_d->frame, m_d->frameGeneration,
                                                       lastSeenGeneration, target, gate, decision,
                                                       m_d->frameDirtyRects);
    if (newer && decision.renderFrame) {
        m_d->frameDisplayedGeneration = m_d->frameGeneration;
        m_d->displayedFrameReleased = false;
        damage = std::move(m_d->frameDirtyRects);
    }
    return newer;
}

bool FreeRdpProcess::pendingFrameDamage(SizeI &frameSize, std::vector<RECT> &damage) const
{
    std::scoped_lock lock(m_d->mutex);
    if (m_d->framesClosed || m_d->frame.empty() || m_d->frameDirtyRects.empty())
        return false;
    frameSize = {m_d->frame.width, m_d->frame.height};
    damage = m_d->frameDirtyRects;
    return true;
}
SizeI FreeRdpProcess::desktopSize() const
{
    std::scoped_lock lock(m_d->mutex);
    return m_d->desktopSize;
}

CursorInfo FreeRdpProcess::cursor() const
{
    std::scoped_lock lock(m_d->mutex);
    return duplicateCursorInfo(m_d->cursor);
}

void FreeRdpProcess::setStateChangedCallback(std::function<void(State)> callback)
{
    std::scoped_lock lock(m_d->mutex);
    m_d->stateChanged = std::move(callback);
}

void FreeRdpProcess::setFrameUpdatedCallback(std::function<void()> callback)
{
    std::scoped_lock lock(m_d->mutex);
    m_d->frameUpdated = std::move(callback);
}

void FreeRdpProcess::setDesktopResizedCallback(std::function<void(const SizeI &)> callback)
{
    std::scoped_lock lock(m_d->mutex);
    m_d->desktopResized = std::move(callback);
}

void FreeRdpProcess::setCursorUpdatedCallback(std::function<void()> callback)
{
    std::scoped_lock lock(m_d->mutex);
    m_d->cursorUpdated = std::move(callback);
}

void FreeRdpProcess::submit(std::function<void(void *, FreeRdpBackend &)> apply)
{
    std::shared_ptr<FreeRdpBackend> backend;
    {
        std::scoped_lock lock(m_d->mutex);
        backend = m_d->backend;
    }

    if (!backend)
        return;

    // The queue is drained by the worker between event waits, so an input
    // request never runs freerdp on this thread. Taking the process lock first
    // and the session lock second keeps that ordering one-way; the context is
    // read under that same lock, since context() would take it again.
    try {
        std::unique_lock<std::mutex> lock;
        rdpContext *context = backend->lockedContext(lock);
        if (!context || backend->stopRequested)
            return;
        backend->appliers.push_back({context, std::move(apply)});
        if (backend->appliers.size() == 1)
            backend->wakeup.signal();
    } catch (const std::system_error &) {
        // The session is being torn down behind this call (stop() frees the
        // backend while an input event still reaches it through a nested
        // message pump). Dropping one input beat beats crashing the process.
    }
}

void FreeRdpProcess::sendFocusIn()
{
    submit([](void *rawContext, FreeRdpBackend &) {
        auto *context = static_cast<rdpContext *>(rawContext);
        if (!context->input)
            return;
        freerdp_input_send_focus_in_event(context->input, currentToggleState());
    });
}

void FreeRdpProcess::sendKey(const KeyIdentifier &key, bool down, bool wasDown)
{
    if (key.scanCode == 0)
        return;

    submit([key, down, wasDown](void *rawContext, FreeRdpBackend &) {
        auto *context = static_cast<rdpContext *>(rawContext);
        if (!context->input)
            return;

        UINT32 rdpScancode = MAKE_RDP_SCANCODE(static_cast<BYTE>(key.scanCode), key.extended);

        if (rdpScancode == RDP_SCANCODE_NUMLOCK_EXTENDED) {
            rdpScancode = RDP_SCANCODE_NUMLOCK;
        } else if (rdpScancode == RDP_SCANCODE_NUMLOCK) {
            if (down)
                freerdp_input_send_keyboard_pause_event(context->input);
            return;
        } else if (rdpScancode == RDP_SCANCODE_RSHIFT_EXTENDED) {
            rdpScancode = RDP_SCANCODE_RSHIFT;
        }

        freerdp_input_send_keyboard_event_ex(context->input, down, wasDown, rdpScancode);
    });
}

void FreeRdpProcess::sendKeyMessage(std::uint32_t message, std::uintptr_t wParam, std::intptr_t lParam)
{
    const auto event = keyEventInfoFromMessage(message, wParam, lParam);
    if (!event)
        return;

    sendKey(event->key, event->down, event->wasDown);
}

void FreeRdpProcess::sendMousePointer(PointI pos, SizeI viewSize, std::uint16_t extraFlags, bool extended)
{
    submit([pos, viewSize, extraFlags, extended](void *rawContext, FreeRdpBackend &backend) {
        auto *context = static_cast<rdpContext *>(rawContext);
        const SizeI desktop = backend.desktopSize;
        if (desktop.width <= 0 || desktop.height <= 0 || viewSize.width <= 0 || viewSize.height <= 0)
            return;

        const PointI mapped = clampToDesktop(PointI{
            pos.x * desktop.width / viewSize.width,
            pos.y * desktop.height / viewSize.height
        }, desktop);

        if (extended) {
            freerdp_client_send_extended_button_event(&toNativeContext(context)->common,
                                                      FALSE, extraFlags, mapped.x, mapped.y);
            return;
        }

        freerdp_client_send_button_event(&toNativeContext(context)->common,
                                         FALSE, extraFlags, mapped.x, mapped.y);
    });
}

void FreeRdpProcess::sendMouseMove(PointI pos, SizeI viewSize)
{
    sendMousePointer(pos, viewSize, PTR_FLAGS_MOVE, false);
}

void FreeRdpProcess::sendMouseButton(MouseButton button, bool down, PointI pos, SizeI viewSize)
{
    if (button == MouseButton::Back || button == MouseButton::Forward) {
        UINT16 flags = (button == MouseButton::Back) ? PTR_XFLAGS_BUTTON1 : PTR_XFLAGS_BUTTON2;
        if (down)
            flags |= PTR_XFLAGS_DOWN;

        sendMousePointer(pos, viewSize, flags, true);
        return;
    }

    UINT16 flags = 0;
    switch (button) {
    case MouseButton::Left:
        flags |= PTR_FLAGS_BUTTON1;
        break;
    case MouseButton::Right:
        flags |= PTR_FLAGS_BUTTON2;
        break;
    case MouseButton::Middle:
        flags |= PTR_FLAGS_BUTTON3;
        break;
    default:
        return;
    }

    if (down)
        flags |= PTR_FLAGS_DOWN;

    sendMousePointer(pos, viewSize, flags, false);
}

void FreeRdpProcess::sendWheel(PointI angleDelta, PointI pos, SizeI viewSize)
{
    int delta = 0;
    bool horizontal = false;
    if (angleDelta.y != 0) {
        delta = angleDelta.y;
    } else if (angleDelta.x != 0) {
        delta = angleDelta.x;
        horizontal = true;
    }
    if (delta == 0)
        return;

    // One applier, so the pointer move and the wheel cannot be reordered
    // against each other or against another session's input.
    submit([pos, viewSize, delta, horizontal](void *rawContext, FreeRdpBackend &backend) {
        auto *context = static_cast<rdpContext *>(rawContext);
        const SizeI desktop = backend.desktopSize;
        if (desktop.width <= 0 || desktop.height <= 0 || viewSize.width <= 0 || viewSize.height <= 0)
            return;

        const PointI mapped = clampToDesktop(PointI{
            pos.x * desktop.width / viewSize.width,
            pos.y * desktop.height / viewSize.height
        }, desktop);

        freerdp_client_send_button_event(&toNativeContext(context)->common,
                                         FALSE, PTR_FLAGS_MOVE, mapped.x, mapped.y);

        int clamped = std::clamp(delta, -255, 255);
        UINT16 flags = horizontal ? PTR_FLAGS_HWHEEL : PTR_FLAGS_WHEEL;
        if (clamped < 0) {
            flags |= PTR_FLAGS_WHEEL_NEGATIVE;
            clamped = 0x100 + clamped;
        }

        flags |= static_cast<UINT16>(clamped);
        freerdp_client_send_wheel_event(&toNativeContext(context)->common, flags);
    });
}

void FreeRdpProcess::requestResize(SizeI size, int desktopScalePercent)
{
    if (size.width <= 0 || size.height <= 0)
        return;

    submit([size, desktopScalePercent](void *rawContext, FreeRdpBackend &) {
        auto *context = static_cast<rdpContext *>(rawContext);
        const SizeI clamped = rdp::session_view::clampedDesktopSize(size);

        NativeRdpContext *nativeContext = toNativeContext(context);
        if (!nativeContext || !nativeContext->disp || !nativeContext->disp->SendMonitorLayout)
            return;

        DISPLAY_CONTROL_MONITOR_LAYOUT layout = {};
        layout.Flags = DISPLAY_CONTROL_MONITOR_PRIMARY;
        layout.Left = 0;
        layout.Top = 0;
        layout.Width = static_cast<UINT32>((clamped.width + 3) & ~3);
        layout.Height = static_cast<UINT32>(clamped.height);
        layout.Orientation = ORIENTATION_LANDSCAPE;
        const rdp::display_scale::DisplayScaleFactors scaleFactors =
            rdp::display_scale::displayScaleFactors(desktopScalePercent);
        layout.DesktopScaleFactor = static_cast<UINT32>(scaleFactors.desktopPercent);
        layout.DeviceScaleFactor = static_cast<UINT32>(scaleFactors.devicePercent);
        // Physical size is in millimetres; 0 means unknown. (It previously
        // carried the pixel size, which claimed a metres-wide monitor.)
        layout.PhysicalWidth = 0;
        layout.PhysicalHeight = 0;
        if (context->settings) {
            freerdp_settings_set_uint32(context->settings, FreeRDP_DesktopScaleFactor,
                                        layout.DesktopScaleFactor);
            freerdp_settings_set_uint32(context->settings, FreeRDP_DeviceScaleFactor,
                                        layout.DeviceScaleFactor);
        }

        nativeContext->disp->SendMonitorLayout(nativeContext->disp, 1, &layout);
    });
}

void FreeRdpProcess::requestRefresh()
{
    submit([](void *rawContext, FreeRdpBackend &backend) {
        auto *context = static_cast<rdpContext *>(rawContext);
        if (!context->update || !context->update->RefreshRect)
            return;

        const SizeI desktop = backend.desktopSize;
        if (desktop.width <= 0 || desktop.height <= 0)
            return;

        RECTANGLE_16 area = {};
        area.left = 0;
        area.top = 0;
        area.right = static_cast<UINT16>(std::clamp(desktop.width, 0, 0xFFFF));
        area.bottom = static_cast<UINT16>(std::clamp(desktop.height, 0, 0xFFFF));
        context->update->RefreshRect(context, 1, &area);
    });
}

void FreeRdpProcess::setFrameVisible(bool visible)
{
    {
        std::scoped_lock lock(m_d->mutex);
        if (m_d->frameVisible == visible)
            return;
        m_d->frameVisible = visible;
        if (!visible) {
            // Neither copy stays pinned for a hidden tab: the pending
            // frame goes here and the view releases its displayed frame
            // (FrameRetentionPolicy). FreeRDP's GDI primary is the one
            // remaining copy and the restore source on return.
            FrameBufferMemory::release(m_d->frame);
            m_d->frameDirtyRects.clear();
            if (m_d->hasFirstFrame && !m_d->framesClosed)
                m_d->displayedFrameReleased = true;
            return;
        }
        if (!rdp::session_view::shouldRequestFrameRestore(
                m_d->framesClosed,
                m_d->frameGeneration != m_d->frameDisplayedGeneration,
                m_d->displayedFrameReleased))
            return;
    }

    // A static desktop may never send another paint. Read the local primary
    // on its worker, under the same update lock as missed-frame recovery.
    submit([](void *context, FreeRdpBackend &) {
        toNativeContext(static_cast<rdpContext *>(context))->restoreFrame = true;
    });
}

void FreeRdpProcess::writeFrameFromContext(void *rawContext, const RECT *dirtyRects,
                                           int dirtyRectCount, bool restore)
{
    const rdpContext *context = static_cast<rdpContext *>(rawContext);
    if (!context || !context->gdi || !context->gdi->primary_buffer)
        return;

    const int width = context->gdi->width;
    const int height = context->gdi->height;
    const int stride = static_cast<int>(context->gdi->stride);
    if (width <= 0 || height <= 0 || stride <= 0)
        return;

    const std::size_t requiredBytes = static_cast<std::size_t>(stride) * static_cast<std::size_t>(height);

    std::function<void(const SizeI &)> desktopCallback;
    std::function<void()> frameCallback;
    std::function<void()> cursorCallback;
    bool firstFrameArrived = false;
    bool desktopSizeChanged = false;
    SizeI desktopSize{width, height};

    {
        std::scoped_lock lock(m_d->mutex);
        if (m_d->framesClosed)
            return;
        if (restore && (!m_d->frameVisible || !m_d->frame.empty()
                        || (m_d->frameGeneration == m_d->frameDisplayedGeneration
                            && !m_d->displayedFrameReleased)))
            return;

        // Input mapping follows the decoded size even when pixels stay in FreeRDP.
        if (m_d->backend)
            m_d->backend->desktopSize = desktopSize;
        if (!m_d->frameVisible) {
            ++m_d->frameGeneration;
            return;
        }
        const bool sizeChanged = m_d->frame.pixels.size() != requiredBytes
            || m_d->frame.width != width
            || m_d->frame.height != height
            || m_d->frame.stride != stride;
        if (sizeChanged) {
            FrameBufferMemory::resize(m_d->frame, width, height, stride, requiredBytes);
        }

        // A resize rebuilds the buffer, so the delta is the whole frame no
        // matter what the batch reported. An empty clipped batch means the
        // caller had no usable rectangles: fall back to a whole-frame copy
        // rather than publishing a frame the display cannot catch up to.
        std::vector<RECT> batch;
        if (!sizeChanged && dirtyRectCount <= static_cast<int>(rdp::session_view::kMaxDirtyRects)) {
            batch = rdp::session_view::expandDirtyRects(
                rdp::session_view::clipDirtyRects(dirtyRects, dirtyRectCount, width, height),
                width, height, 2);
        }
        const bool fullFrame = batch.empty() || !rdp::session_view::copyDirtyRectsFromRaw(
            m_d->frame, context->gdi->primary_buffer, stride, batch);
        if (fullFrame)
            std::memcpy(m_d->frame.pixels.data(), context->gdi->primary_buffer, requiredBytes);

        // Track what the display is still missing: if it already holds the
        // previous generation this batch alone is the delta, otherwise the
        // batch adds to the outstanding regions (collapsing to a full frame
        // past the cap).
        if (m_d->frameDisplayedGeneration == m_d->frameGeneration || fullFrame) {
            m_d->frameDirtyRects =
                fullFrame ? std::vector<RECT>{rdp::session_view::fullFrameRect(width, height)}
                          : std::move(batch);
        } else {
            rdp::session_view::accumulateDirtyRects(m_d->frameDirtyRects, batch, width, height);
        }

        desktopSizeChanged = (m_d->desktopSize.width != width || m_d->desktopSize.height != height);
        m_d->desktopSize = desktopSize;
        if (!restore
            || rdp::session_view::restoreSnapshotAdvancesGeneration(
                   m_d->displayedFrameReleased,
                   m_d->frameGeneration == m_d->frameDisplayedGeneration))
            ++m_d->frameGeneration;
        if (restore)
            m_d->displayedFrameReleased = false;
        firstFrameArrived = !m_d->hasFirstFrame;
        m_d->hasFirstFrame = true;
        if (desktopSizeChanged)
            desktopCallback = m_d->desktopResized;
        frameCallback = m_d->frameUpdated;
        cursorCallback = m_d->cursorUpdated;
    }

    m_d->post(desktopCallback, desktopSize);
    m_d->post(frameCallback);
    if (firstFrameArrived)
        m_d->post(cursorCallback);
}

void FreeRdpProcess::updateStateFromBackend(State state)
{
    std::function<void(State)> callback;

    {
        std::scoped_lock lock(m_d->mutex);
        if (state == State::Finished) {
            m_d->framesClosed = true;
            m_d->displayedFrameReleased = false;
            FrameBufferMemory::release(m_d->frame);
        }
        if (m_d->state == state)
            return;

        m_d->state = state;
        callback = m_d->stateChanged;
    }

    m_d->post(callback, state);
}

void FreeRdpProcess::updateCursorFromBackend(const CursorInfo &cursor)
{
    CursorInfo oldCursor;
    std::function<void()> callback;
    bool emitNow = false;

    {
        std::scoped_lock lock(m_d->mutex);
        oldCursor = std::exchange(m_d->cursor, duplicateCursorInfo(cursor));
        emitNow = m_d->hasFirstFrame;
        callback = m_d->cursorUpdated;
    }

    destroyCursorInfo(oldCursor);
    if (emitNow)
        m_d->post(callback);
}

void FreeRdpProcess::resetCursorFromBackend()
{
    CursorInfo oldCursor;
    std::function<void()> callback;
    bool emitNow = false;

    {
        std::scoped_lock lock(m_d->mutex);
        oldCursor = std::exchange(m_d->cursor, defaultCursorInfo());
        emitNow = m_d->hasFirstFrame;
        callback = m_d->cursorUpdated;
    }

    destroyCursorInfo(oldCursor);
    if (emitNow)
        m_d->post(callback);
}

void FreeRdpProcess::attachClipboardChannel(void *channelContext)
{
    CliprdrClientContext *cliprdr = reinterpret_cast<CliprdrClientContext *>(channelContext);
    if (!cliprdr)
        return;

    std::lock_guard<std::mutex> lock(m_d->clipboardMutex);
    if (!m_d->clipboard)
        m_d->clipboard = std::make_unique<RdpClipboardBridge>();

    m_d->clipboard->attach(cliprdr);
}

void FreeRdpProcess::detachClipboardChannel()
{
    std::lock_guard<std::mutex> lock(m_d->clipboardMutex);
    if (m_d->clipboard)
        m_d->clipboard->detach();
}

FreeRdpProcess::ConnectionInfo FreeRdpProcess::connectionInfo() const
{
    ConnectionInfo info;
    std::scoped_lock lock(m_d->mutex);

    const std::shared_ptr<FreeRdpBackend> backend = m_d->backend;
    if (!backend)
        return info;

    // Backend lock held for the whole read: the worker's teardown frees the
    // context behind the same lock, so the settings cannot disappear mid-read.
    std::unique_lock<std::mutex> backendLock;
    rdpContext *context = backend->lockedContext(backendLock);
    if (!context)
        return info;

    rdpSettings *settings = context->settings;
    if (settings) {
        if (freerdp_settings_get_bool(settings, FreeRDP_SupportGraphicsPipeline)) {
            if (freerdp_settings_get_bool(settings, FreeRDP_GfxAVC444) ||
                freerdp_settings_get_bool(settings, FreeRDP_GfxAVC444v2))
                info.codecName = "H.264 AVC 444";
            else if (freerdp_settings_get_bool(settings, FreeRDP_GfxH264))
                info.codecName = "H.264 AVC 420";
            else
                info.codecName = "GFX";
        } else {
            const UINT32 codecId = freerdp_settings_get_uint32(
                settings, FreeRDP_BitmapCacheV3CodecId);
            switch (codecId) {
            case 1: info.codecName = "NSCodec"; break;
            case 2: info.codecName = "RemoteFX"; break;
            case 3: info.codecName = "ClearCodec"; break;
            default: info.codecName = "Bitmap"; break;
            }
        }
    }

    NativeRdpContext *nativeCtx = toNativeContext(context);
    if (nativeCtx) {
        UINT32 rtt = nativeCtx->rtt.load(std::memory_order_relaxed);
        if (rtt > 0) {
            info.rtt = rtt;
            info.rttAvailable = true;
        }
    }

    if (!info.rttAvailable) {
        rdpAutoDetect *ad = ::autodetect_get(context);
        if (ad) {
            if (ad->netCharAverageRTT > 0) {
                info.rtt = ad->netCharAverageRTT;
                info.rttAvailable = true;
            } else if (ad->netCharBaseRTT > 0) {
                info.rtt = ad->netCharBaseRTT;
                info.rttAvailable = true;
            }
        }
    }

    return info;
}
