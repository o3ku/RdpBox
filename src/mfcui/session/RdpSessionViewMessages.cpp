#include "RdpSessionView.h"

#include "common/rdp/RdpSessionKeyboardHook.h"
#include "common/rdp/RdpInputEventUtil.h"
#include "common/ui/MainWindowShortcuts.h"
#include "mfcui/session/RdpProcessEventBehavior.h"
#include "common/rdp/FrameBufferMemory.h"
#include "common/rdp/FrameRetentionPolicy.h"
#include "common/rdp/RdpFrameDirtyCopy.h"

#include <utility>

namespace rdp::session_view_input
{
KeyboardMessageDisposition handleWindowKeyMessage(CRdpSessionView &target,
                                                  std::uint32_t message,
                                                  std::uintptr_t wParam,
                                                  std::intptr_t lParam)
{
    if (message != WM_KEYDOWN && message != WM_KEYUP && message != WM_SYSKEYDOWN && message != WM_SYSKEYUP)
        return KeyboardMessageDisposition::NotHandled;
    // A disconnected or not-yet-connected pane must not eat keys: without a
    // live session there is nothing to forward them to, and swallowing them
    // leaves the stuck overlay dead to Alt+F4/Tab/Enter.
    if (!target.isSessionKeyboardActive())
        return KeyboardMessageDisposition::NotHandled;

    const bool down = (message == WM_KEYDOWN || message == WM_SYSKEYDOWN);
    const bool controlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shiftDown = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool altDown = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    if (down && ui::isReservedMainWindowShortcut(controlDown,
                                                 shiftDown,
                                                 altDown,
                                                 static_cast<unsigned int>(wParam))) {
        target.noteConsumedLocalShortcutKey(static_cast<unsigned int>(wParam));
        return KeyboardMessageDisposition::PassThrough;
    }

    if (!down && target.consumeReservedShortcutKey(static_cast<unsigned int>(wParam)))
        return KeyboardMessageDisposition::PassThrough;

    target.forwardNativeKeyMessage(static_cast<std::uint32_t>(message),
                                   static_cast<std::uintptr_t>(wParam),
                                   static_cast<std::intptr_t>(lParam));
    return KeyboardMessageDisposition::Handled;
}
}

LRESULT CRdpSessionView::OnRdpStateChanged(WPARAM state, LPARAM generation)
{
    if (!rdp::process_event::shouldHandleProcessEvent(m_processGeneration,
                                                      static_cast<std::uintptr_t>(generation)))
        return 0;

    onStateChanged(static_cast<FreeRdpProcess::State>(state));
    return 0;
}

LRESULT CRdpSessionView::OnRdpFrameUpdated(WPARAM, LPARAM generation)
{
    if (!rdp::process_event::shouldHandleFrameEvent(IsWindowVisible() != FALSE,
                                                    m_processGeneration,
                                                    static_cast<std::uintptr_t>(generation)))
        return 0;

    // Drain any queued frame messages so we only paint the latest.
    MSG msg = {};
    while (::PeekMessageW(&msg, GetSafeHwnd(), WM_APP_RDP_FRAME, WM_APP_RDP_FRAME, PM_REMOVE)) {
        // discarded stale frame notification
    }

    // Invalidate the pending frame's regions now, so the WM_PAINT that
    // follows carries a real update region. RDW_INTERNALPAINT does not: that
    // WM_PAINT only leaves the queue when it is otherwise idle, and a steady
    // frame stream starves it, so the view never repainted (issue #25).
    std::vector<RECT> damage;
    SizeI frame;
    CRect client;
    GetClientRect(&client);
    if (m_process->pendingFrameDamage(frame, damage)) {
        for (const RECT &dirty : damage) {
            const RECT area = rdp::session_view::frameRectInView(dirty, frame, {client.Width(), client.Height()});
            InvalidateRect(&area, FALSE);
        }
    } else {
        Invalidate(FALSE);
    }
    return 0;
}

LRESULT CRdpSessionView::OnRdpCursorUpdated(WPARAM, LPARAM generation)
{
    if (!rdp::process_event::shouldHandleProcessEvent(m_processGeneration,
                                                      static_cast<std::uintptr_t>(generation)))
        return 0;

    updateCursorFromProcess();
    return 0;
}

LRESULT CRdpSessionView::WindowProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_SHOWWINDOW && m_process) {
        const bool visible = wParam != FALSE;
        m_process->setFrameVisible(visible);
        // A hidden live tab must not pin a full-size displayed frame; the
        // restore snapshot repaints it on return. A finished session's
        // frame is the disconnected backdrop and stays.
        const bool sessionLive = m_process->state() == FreeRdpProcess::State::Running
            || m_process->state() == FreeRdpProcess::State::Starting;
        if (rdp::session_view::frameRetentionOnVisibilityChange(visible, sessionLive)
            == rdp::session_view::FrameRetention::ReleaseDisplayedFrame)
            FrameBufferMemory::release(m_cachedFrame);
    }
    if (message == WM_MOUSEACTIVATE) {
        setFocusToFreeRdp();
        return MA_ACTIVATE;
    }

    if (message == WM_IME_SETCONTEXT
        || message == WM_IME_STARTCOMPOSITION
        || message == WM_IME_COMPOSITION
        || message == WM_IME_ENDCOMPOSITION
        || message == WM_IME_NOTIFY
        || message == WM_IME_CHAR
        || message == WM_CHAR
        || message == WM_SYSCHAR
        || message == WM_UNICHAR
        || message == WM_DEADCHAR
        || message == WM_SYSDEADCHAR) {
        return 0;
    }

    const auto keyDisposition =
        rdp::session_view_input::handleWindowKeyMessage(*this, message, wParam, lParam);
    if (keyDisposition == rdp::session_view_input::KeyboardMessageDisposition::PassThrough)
        return CWnd::WindowProc(message, wParam, lParam);
    if (keyDisposition == rdp::session_view_input::KeyboardMessageDisposition::Handled)
        return 0;

    // NotHandled key messages (no live session): let them bubble so the
    // frame, dialogs and Alt+F4 keep working on a disconnected pane.
    if (message == WM_KEYDOWN || message == WM_KEYUP || message == WM_SYSKEYDOWN || message == WM_SYSKEYUP) {
        return CWnd::WindowProc(message, wParam, lParam);
    }

    return CWnd::WindowProc(message, wParam, lParam);
}

bool CRdpSessionView::canCaptureSystemKeys() const
{
    return m_process
        && m_process->state() == FreeRdpProcess::State::Running
        && GetSafeHwnd()
        && IsWindowVisible()
        && ::GetFocus() == GetSafeHwnd();
}

bool CRdpSessionView::isSessionKeyboardActive() const
{
    return m_process && m_process->state() == FreeRdpProcess::State::Running;
}

bool CRdpSessionView::hasWindowFocus() const
{
    return GetSafeHwnd() && ::GetFocus() == GetSafeHwnd();
}

unsigned int CRdpSessionView::activeKeyboardModifiers() const
{
    return m_keyboardState.activeKeyboardModifiers();
}

bool CRdpSessionView::shouldCaptureLowLevelKey(const RdpLowLevelKeyEvent &event,
                                               const RdpKeyboardPhysicalState &physical) const
{
    return m_keyboardState.shouldCaptureLowLevelKey(event, physical);
}

std::uint32_t CRdpSessionView::messageForLowLevelKey(const RdpLowLevelKeyEvent &event,
                                                     const RdpKeyboardPhysicalState &physical) const
{
    return m_keyboardState.messageForLowLevelKey(event, physical);
}

void CRdpSessionView::forwardNativeKeyMessage(std::uint32_t message,
                                              std::uintptr_t wParam,
                                              std::intptr_t lParam)
{
    if (!m_process)
        return;

    const unsigned int virtualKey = static_cast<unsigned int>(wParam);
    const auto event = keyEventInfoFromMessage(message, wParam, lParam);
    if (!event)
        return;

    sendKeyboardActions(m_keyboardState.handleKeyMessage(message,
                                                         virtualKey,
                                                         *event,
                                                         currentKeyboardPhysicalState()));
    releaseKeyboardTargetIfInactive();
}
