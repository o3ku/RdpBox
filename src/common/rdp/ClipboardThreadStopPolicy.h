#pragma once

namespace rdp
{
// Upper bound for joining the clipboard window thread during detach/park.
//
// The thread normally exits at once: the abort event wakes a pending
// clipboard request wait and WM_QUIT ends its message loop. It can still be
// stuck inside a synchronous OLE call into a hung clipboard owner, where no
// event reaches it. Joining without a bound froze the UI thread (detach runs
// inside stop()) for as long as that call lasted. On timeout the caller
// leaks the ClipboardContext instead of freeing memory the thread may still
// touch - the same bounded leak park() already accepts for an abandoned
// session.
constexpr unsigned long kClipboardThreadJoinTimeoutMs = 2000;

// waitResult is a WaitForSingleObject result; WAIT_OBJECT_0 is 0. Anything
// else (WAIT_TIMEOUT, WAIT_FAILED) means the thread may still be running.
constexpr bool clipboardThreadExited(unsigned long waitResult)
{
    return waitResult == 0;
}

static_assert(clipboardThreadExited(0));
static_assert(!clipboardThreadExited(258)); // WAIT_TIMEOUT
static_assert(!clipboardThreadExited(0xFFFFFFFFul)); // WAIT_FAILED
}
