#pragma once

#include <afxwin.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "common/profiles/Profile.h"
#include "common/rdp/FreeRdpProcess.h"
#include "common/rdp/RdpConnectSequence.h"
#include "common/rdp/RustDeskTunnel.h"
#include "common/rdp/RdpRemoteCursorState.h"
#include "common/rdp/RdpResolutionRecovery.h"
#include "common/rdp/RdpSessionKeyboardState.h"
#include "common/rdp/RdpSessionMouseState.h"
#include "common/rdp/RdpSessionViewBehavior.h"
#include "mfcui/session/RdpProcessEventQueueBehavior.h"
#include "mfcui/session/RdpResumeRecovery.h"
#include "common/rdp/RdpKeyboardInputRouter.h"
#include "common/rdp/RdpResizeBurstTracker.h"
#include "common/rdp/RdpSessionKeyboardHook.h"

class CRdpSessionView : public CWnd, public rdp::session_view_input::RdpSystemKeyTarget
{
    DECLARE_DYNAMIC(CRdpSessionView)

public:
    static constexpr UINT WM_APP_RDP_STATE = WM_APP + 101;
    static constexpr UINT WM_APP_RDP_FRAME = WM_APP + 102;
    static constexpr UINT WM_APP_RDP_CURSOR = WM_APP + 103;
    static constexpr UINT WM_APP_RDP_CERT = WM_APP + 104;
    static constexpr UINT WM_APP_TUNNEL_READY = WM_APP + 105;
    static constexpr UINT_PTR kResumeRecoveryTimerId = 3;

    CRdpSessionView();
    ~CRdpSessionView() override;

    bool create(CWnd *parent, const CRect &rect);
    void connectToHost(const Profile &profile);
    void reconnect();
    void setProfile(const Profile &profile) { m_profile = profile; }
    void setReconnectRequestedCallback(std::function<void()> callback);
    void setConnectedCallback(std::function<void()> callback);

    FreeRdpProcess::ConnectionInfo connectionInfo() const;
    bool isConnected() const;
    bool isSessionEnded() const;

    void setResizeSuppressed(bool suppressed);
    void flushPendingResize();
    void handleHostResume(bool autoReconnect);
    void handleBecameVisible();

    bool canCaptureSystemKeys() const override;
    bool hasWindowFocus() const override;
    unsigned int activeKeyboardModifiers() const;
    // True while a live session can actually receive keys; a disconnected
    // pane lets key messages bubble instead of eating them.
    bool isSessionKeyboardActive() const;
    bool shouldCaptureLowLevelKey(const RdpLowLevelKeyEvent &event,
                                  const RdpKeyboardPhysicalState &physical) const override;
    std::uint32_t messageForLowLevelKey(const RdpLowLevelKeyEvent &event,
                                        const RdpKeyboardPhysicalState &physical) const override;
    void noteConsumedLocalShortcutKey(unsigned int virtualKey);
    bool consumeReservedShortcutKey(unsigned int virtualKey);
    void forwardNativeKeyMessage(std::uint32_t message, std::uintptr_t wParam, std::intptr_t lParam) override;
    void releaseKeyboardInputForTargetTransfer() override;

protected:
    afx_msg BOOL OnEraseBkgnd(CDC *dc);
    afx_msg void OnPaint();
    afx_msg void OnSize(UINT type, int cx, int cy);
    afx_msg void OnTimer(UINT_PTR timerId);
    afx_msg void OnSetFocus(CWnd *oldWnd);
    afx_msg void OnKillFocus(CWnd *newWnd);
    afx_msg void OnCancelMode();
    afx_msg void OnCaptureChanged(CWnd *wnd);
    bool shouldForwardMouseMove() const;
    afx_msg void OnMouseLeave();
    bool m_trackingMouseLeave = false;
    afx_msg void OnMouseMove(UINT flags, CPoint point);
    afx_msg void OnLButtonDown(UINT flags, CPoint point);
    afx_msg void OnLButtonDblClk(UINT flags, CPoint point);
    afx_msg void OnLButtonUp(UINT flags, CPoint point);
    afx_msg void OnRButtonDown(UINT flags, CPoint point);
    afx_msg void OnRButtonDblClk(UINT flags, CPoint point);
    afx_msg void OnRButtonUp(UINT flags, CPoint point);
    afx_msg void OnMButtonDown(UINT flags, CPoint point);
    afx_msg void OnMButtonDblClk(UINT flags, CPoint point);
    afx_msg void OnMButtonUp(UINT flags, CPoint point);
    afx_msg BOOL OnMouseWheel(UINT flags, short zDelta, CPoint point);
    afx_msg void OnXButtonDown(UINT flags, UINT nButton, CPoint point);
    afx_msg void OnXButtonUp(UINT flags, UINT nButton, CPoint point);
    afx_msg void OnXButtonDblClk(UINT flags, UINT nButton, CPoint point);
    afx_msg LRESULT OnMouseHWheel(WPARAM wParam, LPARAM lParam);
    afx_msg BOOL OnSetCursor(CWnd *pWnd, UINT nHitTest, UINT message);
    afx_msg UINT OnGetDlgCode();
    afx_msg LRESULT OnRdpStateChanged(WPARAM state, LPARAM generation);
    afx_msg LRESULT OnRdpFrameUpdated(WPARAM, LPARAM generation);
    afx_msg LRESULT OnRdpCursorUpdated(WPARAM, LPARAM generation);
    afx_msg LRESULT OnRdpCertRequest(WPARAM, LPARAM generation);
    afx_msg LRESULT OnTunnelReady(WPARAM, LPARAM attemptPtr);

    DECLARE_MESSAGE_MAP()

    LRESULT WindowProc(UINT message, WPARAM wParam, LPARAM lParam) override;

private:
    friend struct RdpCursorLifecycleTestAccess;
    static constexpr UINT_PTR kMouseMoveTimerId = 2;

    struct ProcessBinding
    {
        HWND hwnd = nullptr;
        std::uintptr_t generation = 0;
        std::mutex certMutex;
        std::optional<rdp::process_event_queue::PendingCertificateRequest> pendingCert;
    };

    void bindProcessCallbacks(std::uintptr_t generation);
    void clearProcessCallbacks();
    bool isCurrentGeneration(std::uintptr_t generation) const;
    void disableLocalIme() const;
    void startProcess();
    void showSequenceFinished();
    void stopProcess(bool showDisconnectedOverlay = true);
    void onStateChanged(FreeRdpProcess::State state);
    void updateCursorFromProcess();
    void applyRemoteCursor();
    void releaseDeferredCursorHandles();
    void setFocusToFreeRdp();
    void showOverlay(const CString &text);
    void clearOverlay();
    void beginResolutionUpdate();
    void beginResumeRecovery();
    void requestDeferredResumeRefreshIfNeeded();
    void syncRecoveryTimer();
    void syncMouseModifiers(UINT mouseFlags);
    RdpKeyboardPhysicalState currentKeyboardPhysicalState() const;
    SizeI currentViewSize() const;
    void releaseCursorHandle();
    void drawOverlay(CDC &dc, const CRect &rect);
    void flushPendingMouseMove();
    void handleMouseButtonDown(UINT flags, CPoint point, MouseButton button, bool allowReconnect);
    void handleMouseButtonUp(UINT flags, CPoint point, MouseButton button);
    void handleXButton(UINT flags, UINT nButton, CPoint point, bool pressed);
    void sendKeyboardAction(const RdpSessionKeyboardState::KeyAction &action);
    void sendKeyboardActions(const std::vector<RdpSessionKeyboardState::KeyAction> &actions);
    void releaseKeyboardTargetIfInactive();
    void sendTrackedMouseButton(MouseButton button, bool down, PointI point);
    void releasePressedMouseButtons();
    void releaseAllPressedKeys();

    std::shared_ptr<FreeRdpProcess> m_process;
    std::shared_ptr<ProcessBinding> m_processBinding;
    std::uintptr_t m_processGeneration = 0;
    bool m_resizeSuppressed = false;
    SizeI m_pendingResize;
    bool m_hasPendingResize = false;
    std::function<void()> m_reconnectRequested;
    std::function<void()> m_connectedCallback;
    RdpSessionKeyboardState m_keyboardState;
    RdpResizeBurstTracker m_resizeBurstTracker;
    RdpResolutionRecovery m_resolutionRecovery;
    RdpResumeRecovery m_resumeRecovery;
    Profile m_profile;
    CString m_overlayText;
    CFont m_overlayFont;
    bool m_reconnecting = false;
    // A reconnect this view started before the previous attempt reached
    // Running. It only settles the overlay; whether a resume may start
    // another attempt is shouldAutoReconnect()'s to say (see RdpSessionAutoReconnect.h).
    bool m_reconnectInFlight = false;
    // Last error reported by the process. It has to outlive the process: a
    // give-up shows it after the session has already been torn down.
    std::string m_lastDisconnectError;
    // Which address the current attempt is on, and what the overlay lists.
    rdp::ConnectSequence m_sequence;
    std::unique_ptr<rdp::RustDeskTunnel> m_tunnel;
    // One tunnel attempt in flight on a worker; the result comes back on the
    // UI thread. Shared with the worker so the view can go away first.
    struct TunnelAttempt
    {
        int port = 0;
        std::string error;
        std::uintptr_t generation = 0;
        std::unique_ptr<rdp::RustDeskTunnel> tunnel;   // owned by the worker until the result lands
    };
    std::shared_ptr<TunnelAttempt> m_tunnelAttempt;
    void beginTunnelCandidate();
    // True while attempts are still being stepped through; a Finished while
    // this is set means "that address failed", not "the session ended".
    bool m_connectSequenceActive = false;
    rdp::session_view::FrameGateState m_frameGate;
    uint64_t m_cachedFrameGeneration = 0;
    FrameBuffer m_cachedFrame;
    HCURSOR m_cursorHandle = nullptr;
    bool m_ownsCursorHandle = false;
    // Set while a call that legitimately runs the window procedure re-entrantly
    // (SetFocus) may swap the cursor under it; see releaseCursorHandle.
    bool m_deferCursorHandleRelease = false;
    std::vector<HCURSOR> m_deferredCursorHandles;
    RdpRemoteCursorState m_remoteCursor;
    bool m_connected = false;
    // Input forwarding is closed while the session process is being stopped:
    // the stop path can pump messages (clipboard/OLE teardown), and an input
    // message delivered in that window must not reach the half-torn-down
    // session. Reopened by the next connectToHost().
    bool m_inputSuspended = false;
    bool m_created = false;
    RdpSessionMouseState m_mouseState;
};
