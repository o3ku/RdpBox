#include <cassert>
#include <cstdio>
#include <cstdlib>

#include "common/rdp/FrameRetentionPolicy.h"

#undef assert
#define assert(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", #condition, __FILE__, __LINE__); std::exit(EXIT_FAILURE); } } while (false)

int main()
{
    using namespace rdp::session_view;

    // A hidden live tab releases its displayed frame; it can be restored
    // from the GDI primary when the tab returns.
    assert(frameRetentionOnVisibilityChange(false, true)
           == FrameRetention::ReleaseDisplayedFrame);
    // A visible pane always keeps the frame it is presenting.
    assert(frameRetentionOnVisibilityChange(true, true)
           == FrameRetention::RetainDisplayedFrame);
    // A disconnected pane keeps its last frame as the backdrop, hidden or
    // not: there is no live primary to restore it from.
    assert(frameRetentionOnVisibilityChange(false, false)
           == FrameRetention::RetainDisplayedFrame);
    assert(frameRetentionOnVisibilityChange(true, false)
           == FrameRetention::RetainDisplayedFrame);

    // Restore is owed when paints arrived while hidden, and also when the
    // displayed frame was released even if the desktop stayed static.
    assert(shouldRequestFrameRestore(false, true, false));
    assert(shouldRequestFrameRestore(false, false, true));
    assert(shouldRequestFrameRestore(false, true, true));
    assert(!shouldRequestFrameRestore(false, false, false));
    // A finished session never restores, whatever was released.
    assert(!shouldRequestFrameRestore(true, true, true));

    // Only the released-displayed snapshot of an already-presented
    // generation advances the generation so the view consumes it.
    assert(restoreSnapshotAdvancesGeneration(true, true));
    assert(!restoreSnapshotAdvancesGeneration(true, false));
    assert(!restoreSnapshotAdvancesGeneration(false, true));
    assert(!restoreSnapshotAdvancesGeneration(false, false));

    return 0;
}
