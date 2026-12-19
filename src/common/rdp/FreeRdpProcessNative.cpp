#include "FreeRdpProcessNative.h"

#include "common/Win32String.h"
#include "common/AppPaths.h"
#include "RdpCursorClassifier.h"
#include "RdpFrameDirtyCopy.h"
#include "RdpPointerAlpha.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cinttypes>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>
#include <utility>
#include <vector>

#include <freerdp/autodetect.h>
#include <freerdp/codec/color.h>
#include <freerdp/constants.h>
#include <freerdp/gdi/gdi.h>
#include <freerdp/input.h>
#include <freerdp/locale/keyboard.h>
#include <freerdp/locale/locale.h>

#include <winpr/wlog.h>
namespace
{
// How long a callback keeps spinning when the owner side is in the middle of
// clearing the owner (it only takes that lock to break the last path back).
constexpr int kOwnerLockSpins = 4096;

// Bumped for every pointer trampoline NativePointer owns, so a Free that
// arrives without a matching New (or after a failed one) cannot read an
// uninitialised CursorInfo.
std::atomic<unsigned long long> g_pointerSerial{0};

bool tryLockOwner(const std::shared_ptr<NativeRdpContext::InvokeLock> &lock)
{
    if (!lock)
        return false;

    for (int spin = 0; spin < kOwnerLockSpins; ++spin) {
        bool expected = false;
        if (lock->locked.compare_exchange_weak(expected, true, std::memory_order_acquire))
            return true;
        std::this_thread::yield();
    }

    return false;
}

// Callers get the owner only for the duration of the call. `locked` is held
// across it, so clearing that pointer can never land between the check and the
// use: once the owner side owns the lock, no callback can start.
class OwnerCall
{
public:
    explicit OwnerCall(NativeRdpContext *context)
        : m_context(context)
        , m_lock(context ? context->locked : nullptr)
    {
        if (tryLockOwner(m_lock)) {
            m_acquired = true;
            m_owner = m_context->owner;
        }
    }

    ~OwnerCall()
    {
        // A caller that lost the race never owns the lock; releasing it would
        // hand the callback route to a third caller while the winner is still
        // using the owner.
        if (m_acquired)
            m_lock->locked.store(false, std::memory_order_release);
    }

    OwnerCall(const OwnerCall &) = delete;
    OwnerCall &operator=(const OwnerCall &) = delete;

    FreeRdpProcess *owner() const { return m_owner; }
    // False when the route was busy (not when the owner is gone for good).
    bool acquired() const { return m_acquired; }

    // Cursor and state notifications both hand a reference the owner indexes by
    // cursor serial, so they go through the same lock as frame delivery.
    void notifyCursor(const CursorInfo &cursor) const
    {
        if (m_owner)
            m_owner->updateCursorFromBackend(cursor);
    }

    void notifyCursorReset() const
    {
        if (m_owner)
            m_owner->resetCursorFromBackend();
    }

private:
    NativeRdpContext *m_context;
    std::shared_ptr<NativeRdpContext::InvokeLock> m_lock;
    FreeRdpProcess *m_owner = nullptr;
    bool m_acquired = false;
};

BOOL nativefreerdp_begin_paint(rdpContext *context)
{
    if (!context || !context->gdi || !context->gdi->primary || !context->gdi->primary->hdc)
        return FALSE;

    HGDI_DC hdc = context->gdi->primary->hdc;
    if (!hdc || !hdc->hwnd || !hdc->hwnd->invalid)
        return FALSE;

    hdc->hwnd->invalid->null = TRUE;
    hdc->hwnd->ninvalid = 0;
    return TRUE;
}

namespace
{
// Hand a paint batch to the owner. A null rect list means the whole frame.
// When the route is busy the batch is not lost silently: the context
// remembers it and the next delivery (or the worker's idle retry) copies the
// whole frame, since the missed rectangles are no longer known.
void deliverFrame(rdpContext *context, const std::vector<RECT> *dirtyRects)
{
    NativeRdpContext *nativeContext = toNativeContext(context);
    if (!nativeContext)
        return;

    const OwnerCall call(nativeContext);
    if (!call.owner()) {
        if (!call.acquired()) {
            nativeContext->frameCopyMissed.store(true, std::memory_order_release);
            WLog_DBG("com.rdpbox.frame", "frame copy skipped: owner route busy");
        }
        return;
    }

    const bool recoverMissed =
        nativeContext->frameCopyMissed.exchange(false, std::memory_order_acq_rel);
    if (!dirtyRects || recoverMissed) {
        if (recoverMissed)
            WLog_DBG("com.rdpbox.frame", "recovering skipped frame copy with a full copy");
        call.owner()->writeFrameFromContext(context);
        return;
    }

    call.owner()->writeFrameFromContext(context, dirtyRects->data(),
                                         static_cast<int>(dirtyRects->size()));
}
}

void nativefreerdp_copy_frame(rdpContext *context)
{
    if (!context)
        return;

    deliverFrame(context, nullptr);
}

void nativefreerdp_copy_frame_rects(rdpContext *context, const std::vector<RECT> &dirtyRects)
{
    if (!context)
        return;

    deliverFrame(context, &dirtyRects);
}

// FreeRDP keeps the batch's dirty rectangles as GDI_RGN entries (x/y/w/h)
// in hdc->hwnd->cinvalid[0..ninvalid-1]. hwnd->invalid is only the single
// union bounding box, never the list. Snapshot the entries up front:
// cinvalid is realloc'd as the batch grows, and the resize path fires
// EndPaint without the update lock held.
std::vector<RECT> snapshotDirtyRects(rdpContext *context)
{
    const int width = context->gdi->width;
    const int height = context->gdi->height;
    HGDI_WND hwnd = context->gdi->primary->hdc->hwnd;
    if (width <= 0 || height <= 0 || !hwnd || !hwnd->cinvalid || hwnd->ninvalid <= 0)
        return {};

    // GDI_RGN coordinates are 32-bit; x + w is done in 64 bit and saturated
    // into long range, and clipDirtyRects then clamps to the frame.
    const auto toLong = [](long long value) {
        if (value < static_cast<long long>(std::numeric_limits<long>::min()))
            return std::numeric_limits<long>::min();
        if (value > static_cast<long long>(std::numeric_limits<long>::max()))
            return std::numeric_limits<long>::max();
        return static_cast<long>(value);
    };

    std::vector<RECT> raw;
    raw.reserve(static_cast<std::size_t>(hwnd->ninvalid));
    for (int i = 0; i < hwnd->ninvalid; ++i) {
        const GDI_RGN &region = hwnd->cinvalid[i];
        RECT rect = {};
        rect.left = toLong(region.x);
        rect.top = toLong(region.y);
        rect.right = toLong(static_cast<long long>(region.x) + region.w);
        rect.bottom = toLong(static_cast<long long>(region.y) + region.h);
        raw.push_back(rect);
    }
    return rdp::session_view::clipDirtyRects(raw.data(), static_cast<int>(raw.size()), width,
                                              height);
}

BOOL nativefreerdp_end_paint(rdpContext *context)
{
    if (!context || !context->gdi || !context->gdi->primary || !context->gdi->primary->hdc)
        return FALSE;

    HGDI_DC hdc = context->gdi->primary->hdc;
    if (!hdc || !hdc->hwnd || !hdc->hwnd->invalid)
        return FALSE;

    // The dirty test is ninvalid > 0, not !invalid->null: on FreeRDP 3.32 a
    // trailing invisible rect can wipe the union back to null while entries
    // remain, and a failed SetRgn bumps ninvalid without filling its slot.
    // A missing list is inconsistent state, so that falls back to a
    // whole-frame copy; zero entries means nothing was painted this batch.
    if (!hdc->hwnd->cinvalid) {
        nativefreerdp_copy_frame(context);
        return TRUE;
    }
    if (hdc->hwnd->ninvalid <= 0)
        return TRUE;

    const std::vector<RECT> dirty = snapshotDirtyRects(context);
    if (dirty.empty()) {
        // Every reported rect clipped away (or only stale zero-area slots):
        // fall back to a whole-frame copy rather than showing nothing new.
        nativefreerdp_copy_frame(context);
        return TRUE;
    }

    nativefreerdp_copy_frame_rects(context, dirty);
    return TRUE;
}

BOOL nativefreerdp_desktop_resize(rdpContext *context)
{
    if (!context || !context->gdi || !context->settings)
        return FALSE;

    if (!gdi_resize(context->gdi,
                    freerdp_settings_get_uint32(context->settings, FreeRDP_DesktopWidth),
                    freerdp_settings_get_uint32(context->settings, FreeRDP_DesktopHeight))) {
        return FALSE;
    }

    nativefreerdp_copy_frame(context);
    return TRUE;
}

BOOL nativefreerdp_pointer_new(rdpContext *context, rdpPointer *pointer)
{
    if (!context || !pointer || !context->gdi)
        return FALSE;

    NativePointer *nativePointer = toNativePointer(pointer);
    nativePointer->cursorSerial = g_pointerSerial.fetch_add(1, std::memory_order_relaxed) + 1;
    const int width = static_cast<int>(pointer->width);
    const int height = static_cast<int>(pointer->height);
    if (width <= 0 || height <= 0) {
        nativePointer->cursorSerial = 0;
        // Degenerate sizes are legal server input; a failed pointer update is
        // fatal in freerdp, so drop the cursor and keep the previous one.
        return TRUE;
    }

    FrameBuffer cursorFrame;
    cursorFrame.width = width;
    cursorFrame.height = height;
    cursorFrame.stride = width * 4;
    cursorFrame.pixels.resize(static_cast<std::size_t>(cursorFrame.stride) * static_cast<std::size_t>(height));

    if (!freerdp_image_copy_from_pointer_data(
            cursorFrame.pixels.data(), PIXEL_FORMAT_BGRA32, static_cast<UINT32>(cursorFrame.stride), 0, 0,
            pointer->width, pointer->height, pointer->xorMaskData, pointer->lengthXorMask,
            pointer->andMaskData, pointer->lengthAndMask, pointer->xorBpp, &context->gdi->palette)) {
        nativePointer->cursorSerial = 0;
        // An undecodable cursor must not kill the session (same fatality rule).
        return TRUE;
    }

    WLog_DBG("com.rdpbox.pointer", "pointer_new %" PRIu32 "x%" PRIu32 " bpp=%" PRIu32 " and=%" PRIu32
             " xor=%" PRIu32 " hotspot=%" PRIu32 ",%" PRIu32,
             pointer->width, pointer->height, pointer->xorBpp, pointer->lengthAndMask, pointer->lengthXorMask,
             pointer->xPos, pointer->yPos);

    // A blank pointer (all pixels zero, no usable AND mask) is how Windows
    // hides the cursor while typing / during IME composition. Without
    // this it would be forced opaque below and drawn as a black square.
    if (RdpPointerAlpha::isBlankPointer(cursorFrame, pointer->andMaskData, pointer->lengthAndMask)) {
        destroyCursorInfo(nativePointer->cursor);
        nativePointer->cursor = CursorInfo{CursorKind::Hidden, nullptr, false};
        return TRUE;
    }

    // A 32bpp pointer whose sender leaves the alpha byte unused (BGRX)
    // decodes to alpha 0 for every pixel, so the classifier cannot tell a
    // black opaque pixel from a transparent one. Recover the alpha from
    // the AND mask now, while it is still at hand; if there is no usable
    // mask the classifier falls back to its opaque last resort.
    const bool alphaResolved = RdpPointerAlpha::applyAndMask(cursorFrame, pointer->andMaskData,
                                                             pointer->lengthAndMask, pointer->xorBpp);

    // A pointer whose resolved alpha is 0 everywhere is fully transparent:
    // the usual hidden-cursor form (AND mask all 1, XOR all 0) at any bpp,
    // which is what Windows sends while typing hides the pointer. The
    // classifier's opaque last resort cannot tell that apart from "no
    // alpha information" and would turn it into a solid black square, so
    // it never gets that far.
    if (alphaResolved && RdpPointerAlpha::isFullyTransparent(cursorFrame)) {
        destroyCursorInfo(nativePointer->cursor);
        nativePointer->cursor = CursorInfo{CursorKind::Hidden, nullptr, false};
        return TRUE;
    }

    destroyCursorInfo(nativePointer->cursor);
    nativePointer->cursor = RdpCursorClassifier::createCursor(
        cursorFrame,
        PointI{static_cast<int>(pointer->xPos), static_cast<int>(pointer->yPos)});
    return TRUE;
}

void nativefreerdp_pointer_free(rdpContext *context, rdpPointer *pointer)
{
    static_cast<void>(context);

    if (!pointer)
        return;

    NativePointer *nativePointer = toNativePointer(pointer);
    if (nativePointer->cursorSerial == 0)
        return; // never handed out by nativefreerdp_pointer_new

    nativePointer->cursorSerial = 0;
    destroyCursorInfo(nativePointer->cursor);
}

BOOL nativefreerdp_pointer_set(rdpContext *context, rdpPointer *pointer)
{
    if (!context || !pointer)
        return FALSE;

    // The lock is held across the hand-off: otherwise an abandoned worker can
    // deliver a cursor to an owner that is already being destroyed.
    NativeRdpContext *nativeContext = toNativeContext(context);
    const OwnerCall call(nativeContext);
    if (!call.owner())
        return TRUE; // a failed pointer update is fatal in freerdp; drop it

    NativePointer *nativePointer = toNativePointer(pointer);
    if (nativePointer->cursorSerial == 0)
        return TRUE; // pointer_new dropped this cursor

    destroyCursorInfo(nativeContext->lastVisibleCursor);
    nativeContext->lastVisibleCursor = duplicateCursorInfo(nativePointer->cursor);
    nativeContext->pointerHidden = false;
    call.notifyCursor(nativePointer->cursor);
    return TRUE;
}

BOOL nativefreerdp_pointer_set_null(rdpContext *context)
{
    NativeRdpContext *nativeContext = toNativeContext(context);
    const OwnerCall call(nativeContext);
    if (!call.owner())
        return TRUE; // never fail a pointer update: freerdp treats it as fatal

    nativeContext->pointerHidden = true;
    call.notifyCursor(CursorInfo{CursorKind::Hidden, nullptr, false});
    return TRUE;
}

BOOL nativefreerdp_pointer_set_default(rdpContext *context)
{
    NativeRdpContext *nativeContext = toNativeContext(context);
    const OwnerCall call(nativeContext);
    if (!call.owner())
        return TRUE; // never fail a pointer update: freerdp treats it as fatal

    // The default pointer is a visible one; a following position-only update
    // must not "un-hide" a stale custom shape over it.
    nativeContext->pointerHidden = false;
    call.notifyCursorReset();
    return TRUE;
}

BOOL nativefreerdp_pointer_set_position(rdpContext *context, UINT32 x, UINT32 y)
{
    static_cast<void>(x);
    static_cast<void>(y);

    NativeRdpContext *nativeContext = context ? toNativeContext(context) : nullptr;
    if (!nativeContext || !nativeContext->pointerHidden)
        return TRUE;

    // The pointer moved without a shape change. After a hidden-pointer update
    // that is the un-hide (typing vanish ending, for example), and the shape
    // to put back is the last one the server showed - dropping the update
    // here left the cursor invisible until the next full pointer PDU.
    nativeContext->pointerHidden = false;
    if (nativeContext->lastVisibleCursor.kind == CursorKind::Hidden)
        return TRUE;

    const OwnerCall call(nativeContext);
    if (!call.owner())
        return TRUE; // never fail a pointer update: freerdp treats it as fatal

    call.notifyCursor(nativeContext->lastVisibleCursor);
    return TRUE;
}

BOOL nativefreerdp_register_pointer(rdpGraphics *graphics)
{
    if (!graphics)
        return FALSE;

    rdpPointer pointer = {};
    pointer.size = sizeof(NativePointer);
    pointer.New = nativefreerdp_pointer_new;
    pointer.Free = nativefreerdp_pointer_free;
    pointer.Set = nativefreerdp_pointer_set;
    pointer.SetNull = nativefreerdp_pointer_set_null;
    pointer.SetDefault = nativefreerdp_pointer_set_default;
    pointer.SetPosition = nativefreerdp_pointer_set_position;
    graphics_register_pointer(graphics, &pointer);
    return TRUE;
}

void nativefreerdp_on_channel_connected(void *context, const ChannelConnectedEventArgs *eventArgs)
{
    NativeRdpContext *nativeContext = reinterpret_cast<NativeRdpContext *>(context);
    if (!nativeContext || !eventArgs)
        return;

    if (std::strcmp(eventArgs->name, DISP_DVC_CHANNEL_NAME) == 0) {
        nativeContext->disp = reinterpret_cast<DispClientContext *>(eventArgs->pInterface);
        return;
    }

    if (std::strcmp(eventArgs->name, CLIPRDR_CHANNEL_NAME) == 0) {
        const OwnerCall call(nativeContext);
        if (call.owner())
            call.owner()->attachClipboardChannel(eventArgs->pInterface);
        return;
    }

    freerdp_client_OnChannelConnectedEventHandler(context, eventArgs);
}

void nativefreerdp_on_channel_disconnected(void *context, const ChannelDisconnectedEventArgs *eventArgs)
{
    NativeRdpContext *nativeContext = reinterpret_cast<NativeRdpContext *>(context);
    if (!nativeContext || !eventArgs)
        return;

    if (std::strcmp(eventArgs->name, DISP_DVC_CHANNEL_NAME) == 0) {
        nativeContext->disp = nullptr;
        return;
    }

    if (std::strcmp(eventArgs->name, CLIPRDR_CHANNEL_NAME) == 0) {
        const OwnerCall call(nativeContext);
        if (call.owner())
            call.owner()->detachClipboardChannel();
        return;
    }

    freerdp_client_OnChannelDisconnectedEventHandler(context, eventArgs);
}
}

NativeRdpContext *toNativeContext(rdpContext *context)
{
    return reinterpret_cast<NativeRdpContext *>(context);
}

const NativeRdpContext *toNativeContext(const rdpContext *context)
{
    return reinterpret_cast<const NativeRdpContext *>(context);
}

NativePointer *toNativePointer(rdpPointer *pointer)
{
    return reinterpret_cast<NativePointer *>(pointer);
}

CursorInfo defaultCursorInfo()
{
    return CursorInfo{CursorKind::Arrow, nullptr, false};
}

void destroyCursorInfo(CursorInfo &cursor)
{
#ifdef _WIN32
    if (cursor.ownsHandle && cursor.handle)
        DestroyCursor(cursor.handle);
#endif

    cursor.handle = nullptr;
    cursor.ownsHandle = false;
    if (cursor.kind == CursorKind::Custom)
        cursor.kind = CursorKind::Arrow;
}

CursorInfo duplicateCursorInfo(const CursorInfo &cursor)
{
    if (!cursor.handle)
        return CursorInfo{cursor.kind, nullptr, false};

#ifdef _WIN32
    HCURSOR copyHandle = CopyCursor(cursor.handle);
    if (!copyHandle)
        return CursorInfo{cursor.kind, nullptr, false};

    return CursorInfo{cursor.kind, copyHandle, true};
#else
    // No native cursor duplication off Windows; share the (unowned) handle.
    return CursorInfo{cursor.kind, cursor.handle, false};
#endif
}

PointI clampToDesktop(PointI point, SizeI desktop)
{
    if (desktop.width <= 0 || desktop.height <= 0)
        return {};

    return PointI{
        std::clamp(point.x, 0, desktop.width - 1),
        std::clamp(point.y, 0, desktop.height - 1)
    };
}

UINT16 currentToggleState()
{
#ifdef _WIN32
    UINT16 syncFlags = 0;

    if (GetKeyState(VK_NUMLOCK) & 0x1)
        syncFlags |= KBD_SYNC_NUM_LOCK;
    if (GetKeyState(VK_CAPITAL) & 0x1)
        syncFlags |= KBD_SYNC_CAPS_LOCK;
    if (GetKeyState(VK_SCROLL) & 0x1)
        syncFlags |= KBD_SYNC_SCROLL_LOCK;
    if (GetKeyState(VK_KANA) & 0x1)
        syncFlags |= KBD_SYNC_KANA_LOCK;

    return syncFlags;
#else
    // ponytail: no GetKeyState equivalent here; send no toggle state and let
    // the remote own it. Query X11 if toggle sync ever matters.
    return 0;
#endif
}

BOOL nativefreerdp_pre_connect(freerdp *instance)
{
    if (!instance || !instance->context || !instance->context->settings)
        return FALSE;

    rdpSettings *settings = instance->context->settings;

    if (!freerdp_settings_set_uint32(settings, FreeRDP_OsMajorType, OSMAJORTYPE_WINDOWS))
        return FALSE;
    if (!freerdp_settings_set_uint32(settings, FreeRDP_OsMinorType, OSMINORTYPE_WINDOWS_NT))
        return FALSE;

    UINT32 width = freerdp_settings_get_uint32(settings, FreeRDP_DesktopWidth);
    if (width > 0) {
        width = (width + 3U) & ~3U;
        if (!freerdp_settings_set_uint32(settings, FreeRDP_DesktopWidth, width))
            return FALSE;
    }

    DWORD keyboardLayoutId = freerdp_settings_get_uint32(settings, FreeRDP_KeyboardLayout);
#ifdef _WIN32
    CHAR name[KL_NAMELENGTH + 1] = {};
    if (GetKeyboardLayoutNameA(name)) {
        errno = 0;
        const unsigned long layout = std::strtoul(name, nullptr, 16);
        if (errno == 0)
            keyboardLayoutId = static_cast<DWORD>(layout);
    }

    if (keyboardLayoutId == 0) {
        const HKL layout = GetKeyboardLayout(0);
        keyboardLayoutId = static_cast<DWORD>((reinterpret_cast<std::uintptr_t>(layout) >> 16) & 0xFFFF);
    }
#endif

    if (keyboardLayoutId == 0)
        freerdp_detect_keyboard_layout_from_system_locale(&keyboardLayoutId);
    if (keyboardLayoutId == 0)
        keyboardLayoutId = ENGLISH_UNITED_STATES;
    if (!freerdp_settings_set_uint32(settings, FreeRDP_KeyboardLayout, keyboardLayoutId))
        return FALSE;

    PubSub_SubscribeChannelConnected(instance->context->pubSub, nativefreerdp_on_channel_connected);
    PubSub_SubscribeChannelDisconnected(instance->context->pubSub, nativefreerdp_on_channel_disconnected);

    rdpAutoDetect *ad = ::autodetect_get(instance->context);
    if (ad) {
        ad->NetworkCharacteristicsResult = [](
            rdpAutoDetect *autodetect, RDP_TRANSPORT_TYPE,
            UINT16, const rdpNetworkCharacteristicsResult *result) -> BOOL {
            if (result && result->averageRTT > 0) {
                auto *ctx = toNativeContext(autodetect->context);
                if (ctx)
                    ctx->rtt.store(result->averageRTT, std::memory_order_relaxed);
            }
            return TRUE;
        };
        ad->BandwidthMeasureResults = [](
            rdpAutoDetect *autodetect, RDP_TRANSPORT_TYPE,
            UINT16, UINT16, UINT32 timeDelta, UINT32) -> BOOL {
            if (timeDelta > 0) {
                auto *ctx = toNativeContext(autodetect->context);
                if (ctx)
                    ctx->rtt.store(timeDelta, std::memory_order_relaxed);
            }
            return TRUE;
        };
    }

    return TRUE;
}

BOOL nativefreerdp_post_connect(freerdp *instance)
{
    if (!instance || !instance->context || !instance->context->update)
        return FALSE;

    // Once per session: post_connect can run again on reconnect, and gdi_init
    // over a live primary buffer replaces it without freeing the old one.
    // context->gdi is the gate and it belongs to this context, so a second
    // session initialises its own surface instead of inheriting this one.
    if (!instance->context->gdi) {
        if (!gdi_init(instance, PIXEL_FORMAT_BGRX32))
            return FALSE;
    }

    instance->context->update->BeginPaint = nativefreerdp_begin_paint;
    instance->context->update->EndPaint = nativefreerdp_end_paint;
    instance->context->update->DesktopResize = nativefreerdp_desktop_resize;
    nativefreerdp_register_pointer(instance->context->graphics);

    {
        const OwnerCall call(toNativeContext(instance->context));
        if (call.owner())
            call.owner()->updateStateFromBackend(FreeRdpProcess::State::Running);
    }

    nativefreerdp_copy_frame(instance->context);
    return TRUE;
}

void nativefreerdp_post_disconnect(freerdp *instance)
{
    if (!instance || !instance->context)
        return;

    PubSub_UnsubscribeChannelConnected(instance->context->pubSub, nativefreerdp_on_channel_connected);
    PubSub_UnsubscribeChannelDisconnected(instance->context->pubSub, nativefreerdp_on_channel_disconnected);

    // gdi_free clears context->gdi, so a second disconnect of a session is a
    // no-op and nothing here is shared with another session's surface.
    if (!instance->context->gdi)
        return;

    gdi_free(instance);
}

BOOL nativefreerdp_authenticate_ex(freerdp *instance, char **username, char **password,
                                   char **domain, rdp_auth_reason reason)
{
    static_cast<void>(reason);

    if (!instance || !instance->context || !instance->context->settings || !username || !password || !domain)
        return FALSE;

    const char *settingUser = freerdp_settings_get_string(instance->context->settings, FreeRDP_Username);
    const char *settingPassword = freerdp_settings_get_string(instance->context->settings, FreeRDP_Password);
    const char *settingDomain = freerdp_settings_get_string(instance->context->settings, FreeRDP_Domain);
    if (!settingUser || !settingPassword)
        return FALSE;

    free(*username);
    free(*password);
    free(*domain);

    *username = nullptr;
    *password = nullptr;
    *domain = nullptr;

    *username = _strdup(settingUser);
    *password = _strdup(settingPassword);
    *domain = settingDomain ? _strdup(settingDomain) : _strdup("");

    if (*username && *password && *domain)
        return TRUE;

    free(*username);
    free(*password);
    free(*domain);
    *username = nullptr;
    *password = nullptr;
    *domain = nullptr;
    return FALSE;
}

DWORD nativefreerdp_verify_certificate_ex(freerdp *instance, const char *host, UINT16 port,
                                          const char *commonName, const char *subject,
                                          const char *issuer, const char *fingerprint, DWORD flags)
{
    static_cast<void>(flags);

    NativeRdpContext *nativeContext = instance ? toNativeContext(instance->context) : nullptr;
    if (!nativeContext)
        return 0;

    if (nativeContext->ignoreCertificate)
        return 2;

    // The prompt blocks until the user answers, so the lock is held for the
    // whole exchange: an owner that closes the session meanwhile waits for it
    // instead of being called into after it is gone.
    const OwnerCall call(nativeContext);
    if (!call.owner())
        return 0;

    FreeRdpProcess::CertificateChallenge challenge;
    challenge.host = wideFromUtf8(host ? host : "");
    challenge.port = port;
    challenge.commonName = wideFromUtf8(commonName ? commonName : "");
    challenge.subject = wideFromUtf8(subject ? subject : "");
    challenge.issuer = wideFromUtf8(issuer ? issuer : "");
    challenge.fingerprint = wideFromUtf8(fingerprint ? fingerprint : "");
    challenge.changed = false;

    return call.owner()->challengeCertificate(challenge) ? 2 : 0;
}

DWORD nativefreerdp_verify_changed_certificate_ex(freerdp *instance, const char *host, UINT16 port,
                                                  const char *commonName, const char *subject,
                                                  const char *issuer, const char *newFingerprint,
                                                  const char *oldSubject, const char *oldIssuer,
                                                  const char *oldFingerprint, DWORD flags)
{
    static_cast<void>(oldSubject);
    static_cast<void>(oldIssuer);
    static_cast<void>(oldFingerprint);
    static_cast<void>(flags);

    NativeRdpContext *nativeContext = instance ? toNativeContext(instance->context) : nullptr;
    if (!nativeContext)
        return 0;

    if (nativeContext->ignoreCertificate)
        return 2;

    const OwnerCall call(nativeContext);
    if (!call.owner())
        return 0;

    FreeRdpProcess::CertificateChallenge challenge;
    challenge.host = wideFromUtf8(host ? host : "");
    challenge.port = port;
    challenge.commonName = wideFromUtf8(commonName ? commonName : "");
    challenge.subject = wideFromUtf8(subject ? subject : "");
    challenge.issuer = wideFromUtf8(issuer ? issuer : "");
    challenge.fingerprint = wideFromUtf8(newFingerprint ? newFingerprint : "");
    challenge.changed = true;

    return call.owner()->challengeCertificate(challenge) ? 2 : 0;
}

// Outside the file-local namespace: the worker loop in FreeRdpProcess.cpp
// calls it.
void nativefreerdp_retry_missed_frame(rdpContext *context)
{
    if (!context || !context->update || !context->gdi)
        return;

    NativeRdpContext *nativeContext = toNativeContext(context);
    if (!nativeContext || !nativeContext->frameCopyMissed.load(std::memory_order_acquire))
        return;

    // Same lock order as EndPaint (update lock, then the owner route), and
    // the update lock keeps the primary buffer from being drawn or resized
    // while it is copied.
    rdp_update_lock(context->update);
    if (context->gdi->primary_buffer)
        deliverFrame(context, nullptr);
    rdp_update_unlock(context->update);
}

void nativefreerdp_detach_owner(NativeRdpContext *context)
{
    if (!context)
        return;

    const std::shared_ptr<NativeRdpContext::InvokeLock> lock = context->locked;
    if (!lock) {
        context->owner = nullptr;
        return;
    }

    // Every callback is bounded (frames, cursors, clipboard, and a cert prompt
    // that stop() has already been let out of), so waiting for the current one
    // to finish terminates; taking the lock by force would not.
    while (lock->locked.exchange(true, std::memory_order_acquire))
        std::this_thread::yield();

    context->owner = nullptr;
    lock->locked.store(false, std::memory_order_release);
}

BOOL nativefreerdp_global_init()
{
    return TRUE;
}

void nativefreerdp_global_uninit()
{
}

// FreeRDP's add-in loader derives DeviceRedirection from these three RDP8
// flags ("these RDP8 features require rdpdr") and then loads the Windows
// rdpdr add-in, whose process-wide window class makes a second connection
// in this process fail post-connect with ERROR_CLASS_ALREADY_EXISTS. Hide
// the flags only while the add-ins load: NetworkAutoDetect is read again
// during the handshake (early capability flags, RTT autodetect).
BOOL nativefreerdp_load_channels(freerdp *instance)
{
    if (!instance || !instance->context || !instance->context->settings)
        return FALSE;

    rdpSettings *settings = instance->context->settings;
    const BOOL networkAutoDetect = freerdp_settings_get_bool(settings, FreeRDP_NetworkAutoDetect);
    const BOOL heartbeatPdu = freerdp_settings_get_bool(settings, FreeRDP_SupportHeartbeatPdu);
    const BOOL multitransport = freerdp_settings_get_bool(settings, FreeRDP_SupportMultitransport);

    freerdp_settings_set_bool(settings, FreeRDP_NetworkAutoDetect, FALSE);
    freerdp_settings_set_bool(settings, FreeRDP_SupportHeartbeatPdu, FALSE);
    freerdp_settings_set_bool(settings, FreeRDP_SupportMultitransport, FALSE);

    const BOOL rc = freerdp_client_load_channels(instance);

    freerdp_settings_set_bool(settings, FreeRDP_NetworkAutoDetect, networkAutoDetect);
    freerdp_settings_set_bool(settings, FreeRDP_SupportHeartbeatPdu, heartbeatPdu);
    freerdp_settings_set_bool(settings, FreeRDP_SupportMultitransport, multitransport);
    return rc;
}
BOOL nativefreerdp_client_new(freerdp *instance, rdpContext *context)
{
    if (!instance || !context)
        return FALSE;

    instance->PreConnect = nativefreerdp_pre_connect;
    instance->PostConnect = nativefreerdp_post_connect;
    instance->PostDisconnect = nativefreerdp_post_disconnect;
    instance->AuthenticateEx = nativefreerdp_authenticate_ex;
    instance->VerifyCertificateEx = nativefreerdp_verify_certificate_ex;
    instance->VerifyChangedCertificateEx = nativefreerdp_verify_changed_certificate_ex;
    // freerdp_client_common_new installed freerdp_client_load_channels;
    // every load path (ClientStart and the reload inside freerdp_connect)
    // goes through the instance hook, so wrap it here.
    instance->LoadChannels = nativefreerdp_load_channels;
    return TRUE;
}

void nativefreerdp_client_free(freerdp *instance, rdpContext *context)
{
    static_cast<void>(instance);
    if (NativeRdpContext *nativeContext = context ? toNativeContext(context) : nullptr) {
        destroyCursorInfo(nativeContext->lastVisibleCursor);
        // The raw context memory is free()d by freerdp right after this call;
        // without dropping it here the shared_ptr control block leaks per connection.
        nativeContext->locked.reset();
    }
}
int nativefreerdp_client_start(rdpContext *context)
{
    if (!context || !context->instance)
        return -1;

    return nativefreerdp_load_channels(context->instance) ? 0 : -1;
}

int nativefreerdp_client_stop(rdpContext *context)
{
    static_cast<void>(context);
    return 0;
}
