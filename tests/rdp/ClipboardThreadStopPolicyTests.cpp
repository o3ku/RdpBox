#include <cassert>

#include "common/rdp/ClipboardThreadStopPolicy.h"

int main()
{
    using rdp::clipboardThreadExited;
    using rdp::kClipboardThreadJoinTimeoutMs;

    // The join is bounded well below the 30s clipboard request timeout and
    // the 20s stop grace it used to extend without limit.
    assert(kClipboardThreadJoinTimeoutMs > 0);
    assert(kClipboardThreadJoinTimeoutMs <= 5000);

    assert(clipboardThreadExited(0)); // WAIT_OBJECT_0: thread exited
    assert(!clipboardThreadExited(258)); // WAIT_TIMEOUT: leak, do not free
    assert(!clipboardThreadExited(0xFFFFFFFFul)); // WAIT_FAILED: same
    return 0;
}
