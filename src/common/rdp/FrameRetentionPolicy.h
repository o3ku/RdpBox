#pragma once

namespace rdp::session_view
{
// Which full-size frames a session pane may keep while it is not on screen.
//
// A live session can always repaint the pane from FreeRDP's GDI primary
// (the restoreFrame snapshot), so a hidden tab must not pin its displayed
// frame: with the pending frame already released on hide, that displayed
// copy was the third full-size buffer per session (~33 MiB at 4K).
//
// A finished session has no primary to restore from. Its last presented
// frame is the disconnected pane's backdrop and is retained across tab
// switches by design; only an explicit stop/reconnect releases it.
enum class FrameRetention
{
    RetainDisplayedFrame,
    ReleaseDisplayedFrame,
};

inline FrameRetention frameRetentionOnVisibilityChange(bool visible, bool sessionLive)
{
    return (!visible && sessionLive) ? FrameRetention::ReleaseDisplayedFrame
                                     : FrameRetention::RetainDisplayedFrame;
}

// Becoming visible owes the pane a restore snapshot when frames arrived
// while it was hidden (generation advanced past what was presented) or
// when the displayed frame was released on hide. The second case matters
// for a static desktop: no paint arrives while hidden, so the generation
// never advances and the old "generation already presented" shortcut
// would leave the pane blank until the server happened to paint.
inline bool shouldRequestFrameRestore(bool framesClosed,
                                      bool generationAdvanced,
                                      bool displayedFrameReleased)
{
    return !framesClosed && (generationAdvanced || displayedFrameReleased);
}

// A restore snapshot of an already-presented generation normally keeps
// that generation (it is the same content). When the displayed copy was
// released on hide, the snapshot is a new presentation: advancing the
// generation is what lets the view consume it instead of discarding it
// as already seen.
inline bool restoreSnapshotAdvancesGeneration(bool displayedFrameReleased,
                                              bool generationAlreadyPresented)
{
    return displayedFrameReleased && generationAlreadyPresented;
}
}
