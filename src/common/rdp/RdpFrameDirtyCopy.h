#pragma once

// On Windows RECT comes from windows.h; elsewhere NativeTypes.h provides
// the shim. The header must bring it in itself: translation units that
// include only this header (e.g. the delivery tests) do not include
// windows.h first, and MSVC otherwise fails with RECT undeclared.
#ifdef _WIN32
#include <windows.h>
#endif

#include "common/NativeTypes.h"

#include <cstddef>
#include <vector>

namespace rdp::session_view
{
// Dirty-rect frame delivery (P4-1/P4-2): the worker copies only the
// rectangles FreeRDP reports as changed into its resident frame, and the UI
// copies only the rectangles accumulated since it last presented into its
// display frame. Rects use the Win32 convention (right/bottom exclusive)
// and are always clipped to the frame before use.

// Max dirty rects tracked between display updates; past this the list
// collapses to a single full-frame rect, so a lagging UI pays one full copy
// instead of tracking hundreds of small rects.
inline constexpr std::size_t kMaxDirtyRects = 128;

RECT fullFrameRect(int width, int height);
// Map a frame rectangle to the stretched view, rounding outwards.
RECT frameRectInView(const RECT &rect, SizeI frame, SizeI view);

// Clip rects to the frame and drop empties. A null list or count <= 0 yields
// an empty list.
std::vector<RECT> clipDirtyRects(const RECT *rects, int count, int width, int height);

// Grow each rect by margin pixels on every side, clipped to the frame.
// FreeRDP's invalid regions can end exactly at a glyph's edge, leaving the
// antialiased fringe (or the previous text caret) outside the batch: those
// columns keep stale pixels and read as thin vertical lines between letters
// until a later batch happens to cover them. Expanding the batch before
// both the worker copy and the damage hand-off keeps the resident frame,
// the display frame, and the repaint region in agreement.
std::vector<RECT> expandDirtyRects(const std::vector<RECT> &rects, int width, int height,
                                   long margin);

// Merge a new batch into the rectangles changed since the display was last
// updated.
void accumulateDirtyRects(std::vector<RECT> &accumulated, const std::vector<RECT> &batch,
                          int width, int height);

// Copy only the dirty rectangles from source into target. Both frames must
// have the same dimensions; returns false otherwise (the caller falls back
// to a full copy after resizing). Row strides may differ between the frames.
bool copyDirtyRects(FrameBuffer &target, const FrameBuffer &source,
                    const std::vector<RECT> &rects);

// Copy only the dirty rectangles from a raw source buffer (row stride
// sourceStride bytes) into target. The caller guarantees the source holds a
// full frame of sourceStride * height bytes; returns false when the target
// cannot hold the rows.
bool copyDirtyRectsFromRaw(FrameBuffer &target, const std::uint8_t *source, int sourceStride,
                           const std::vector<RECT> &rects);

// Bring target up to date with source: resize + full copy when the dimensions
// differ, dirty-rect copy otherwise. An empty list or a single full-frame
// rect takes the memcpy fast path.
void presentFrame(FrameBuffer &target, const FrameBuffer &source,
                  const std::vector<RECT> &rects);
}
