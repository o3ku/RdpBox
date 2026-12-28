#pragma once

#include "FreeRdpProcess.h"

#include <atomic>
#include <memory>

#include <freerdp/channels/channels.h>
#include <freerdp/client.h>
#include <freerdp/client/channels.h>
#include <freerdp/client/cliprdr.h>
#include <freerdp/client/disp.h>
#include <freerdp/freerdp.h>
#include <freerdp/graphics.h>

#ifndef _WIN32
#include <winpr/winpr.h>
#endif

struct NativeRdpContext
{
    rdpClientContext common;
    // Every freerdp callback reaches back to the owning process through
    // `owner`, and an abandoned worker outlives it. `locked` is the contract:
    // callbacks hold it across the call, whoever clears it has released the
    // context, so no new call can start while the owner is being taken apart.
    struct InvokeLock
    {
        std::atomic_bool locked{false};
    };

    FreeRdpProcess *owner = nullptr;
    std::shared_ptr<InvokeLock> locked;
    DispClientContext *disp = nullptr;
    std::atomic<UINT32> rtt{0};
    // The last cursor the server actually showed, and whether the pointer is
    // currently hidden. A position-only update after a hidden one is the
    // un-hide: no shape rides along, so the last visible cursor goes back out.
    CursorInfo lastVisibleCursor{};
    bool pointerHidden = false;
    // Set when a paint batch could not reach the owner (another callback
    // held the route past the spin budget). Dirty-rect delivery only copies
    // what changed, so a dropped batch would stay stale on screen until that
    // region repaints; the next delivery copies the whole frame instead.
    std::atomic_bool frameCopyMissed{false};
    bool restoreFrame = false; // worker only, requested when a hidden tab returns
};

struct NativePointer : rdpPointer
{
    CursorInfo cursor;
    // Non-zero once nativefreerdp_pointer_new finished; the Free callback only
    // touches `cursor` when it was really set.
    unsigned long long cursorSerial = 0;
};

NativeRdpContext *toNativeContext(rdpContext *context);
const NativeRdpContext *toNativeContext(const rdpContext *context);
NativePointer *toNativePointer(rdpPointer *pointer);

CursorInfo defaultCursorInfo();
void destroyCursorInfo(CursorInfo &cursor);
CursorInfo duplicateCursorInfo(const CursorInfo &cursor);
PointI clampToDesktop(PointI point, SizeI desktop);
UINT16 currentToggleState();

// Blocks until no callback is inside the context, then clears its owner for
// good. Used when stop() gives up on a worker: the worker outlives the
// process, so the route back has to be severed before stop() returns.
void nativefreerdp_detach_owner(NativeRdpContext *context);

// Worker-loop tick: when the last paint batch was dropped and nothing has
// painted since, copy the whole frame now (under the update lock) instead of
// waiting for the next server update.
void nativefreerdp_retry_missed_frame(rdpContext *context);

BOOL nativefreerdp_global_init();
void nativefreerdp_global_uninit();
BOOL nativefreerdp_client_new(freerdp *instance, rdpContext *context);
void nativefreerdp_client_free(freerdp *instance, rdpContext *context);
int nativefreerdp_client_start(rdpContext *context);
int nativefreerdp_client_stop(rdpContext *context);
