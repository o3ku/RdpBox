#pragma once

#include "common/NativeTypes.h"
#include "common/profiles/Profile.h"
#include "common/rdp/FreeRdpProcess.h"
#include "common/rdp/RdpConnectSequence.h"
#include "common/rdp/RdpFrameWakeup.h"
#include "common/rdp/RdpKeyboardInputRouter.h"
#include "common/rdp/RdpSessionKeyboardHook.h"
#include "common/rdp/RdpSessionMouseState.h"
#include "common/rdp/RdpSessionViewBehavior.h"
#include "common/rdp/RdpResizeBurstTracker.h"
#include "common/rdp/RdpRemoteCursorState.h"
#include "common/rdp/RdpResolutionRecovery.h"

#include <QPixmap>
#include <QPointer>
#include <QWidget>

#include <chrono>
#include <functional>
#include <memory>
#include <vector>

class QLabel;
class QTimer;
class QWindow;

class QtRdpSessionWidget : public QWidget, public rdp::session_view_input::RdpSystemKeyTarget
{
    Q_OBJECT

public:
    explicit QtRdpSessionWidget(Profile profile, bool consoleSession = false,
                                QWidget *parent = nullptr);
    ~QtRdpSessionWidget() override;

    void connectToHost();
    void reconnect();
    // Replaces the profile snapshot a reconnect will use, without touching
    // the live session (Edit from the tab menu / connection list).
    void setProfile(Profile profile) { m_profile = std::move(profile); }
    const Profile &profile() const { return m_profile; }
    bool consoleSession() const { return m_consoleSession; }
    void handleHostResume(bool autoReconnect);
    void handleBecameVisible();
    bool isConnected() const;
    FreeRdpProcess::State state() const;
    FreeRdpProcess::ConnectionInfo connectionInfo() const;
    void setStateChangedCallback(std::function<void(FreeRdpProcess::State)> callback);

protected:
    bool event(QEvent *event) override;
    bool nativeEvent(const QByteArray &eventType, void *message, long *result) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

    // RdpSystemKeyTarget: WH_KEYBOARD_LL hook entry points (Win/Alt+Tab/Esc...).
    bool canCaptureSystemKeys() const override;
    bool hasWindowFocus() const override;
    bool shouldCaptureLowLevelKey(const RdpLowLevelKeyEvent &event,
                                  const RdpKeyboardPhysicalState &physical) const override;
    std::uint32_t messageForLowLevelKey(const RdpLowLevelKeyEvent &event,
                                        const RdpKeyboardPhysicalState &physical) const override;
    void forwardNativeKeyMessage(std::uint32_t message,
                                 std::uintptr_t wParam,
                                 std::intptr_t lParam) override;
    void releaseKeyboardInputForTargetTransfer() override;

private:
    friend struct RdpCursorLifecycleTestAccess;
    // Hover only reaches the remote session while this pane owns the input.
    bool shouldForwardMouseMove() const;
    void bindProcessCallbacks();
    void clearProcessCallbacks();
    // asyncStop retires the process through closeAsync (stop signalled
    // synchronously, grace wait in the background) while keeping the tab and
    // its disconnected overlay; used for inactive tabs on host resume, where
    // no new attempt follows and a synchronous grace per tab froze the UI.
    void stopProcess(bool showDisconnectedOverlay = false, bool closing = false,
                     bool asyncStop = false);
    const rdp::ConnectCandidate *prepareCandidate();
    void startCandidate(const rdp::ConnectCandidate &candidate);
    // Only an intermediate failure returns a prepared candidate for the caller to start.
    const rdp::ConnectCandidate *updateState(FreeRdpProcess::State state);
    void consumeFrame();
    void updateCursor();
    // Applies the session cursor: pixel-exact QCursor from the duplicated
    // HCURSOR when one is at hand, stock shape otherwise.
    void setSessionCursor(const CursorInfo &cursor);
    void applyRemoteCursor();
    bool sessionOwnsWindowFocus() const;
    void beginResolutionUpdate();
    void syncRecoveryTimer();
    void handleRecoveryTimer();
    void requestResize();
    void handleResizeTimer();
    void flushPendingMouseMove();
    void handleMouseMoveTimer();
    // Logical (device-independent) size; only for mapping frame damage
    // back to widget coordinates.
    SizeI viewSize() const;
    // Physical size for anything reported on behalf of the session
    // (desktop size, pointer mapping): the remote desktop is sized in
    // physical pixels and scaled by desktopScalePercent(). Zero while
    // the pane is not laid out.
    SizeI reportedViewSize() const;
    int desktopScalePercent() const;
    PointI pointFromMouseEvent(const QMouseEvent *event) const;
    unsigned int mouseFlagsFromEvent(const QMouseEvent *event) const;
    void syncMouseModifiers(unsigned int mouseFlags);
    void sendMouseButton(QMouseEvent *event, bool down);
    void sendKeyEvent(QKeyEvent *event, bool down);
    void sendKeyboardAction(const RdpKeyboardInputRouter::KeyAction &action);
    void sendKeyboardActions(const std::vector<RdpKeyboardInputRouter::KeyAction> &actions);
    void releasePressedMouseButtons();
    void releaseAllPressedKeys();

    Profile m_profile;
    // Session-level console/admin override; survives reconnect and Edit
    // profile sync (setProfile replaces only the profile snapshot).
    bool m_consoleSession = false;
    rdp::ConnectSequence m_sequence;
    // Attempts are still being stepped through: Finished means "that address failed".
    bool m_connectSequenceActive = false;
    std::shared_ptr<FreeRdpProcess> m_process;
    std::shared_ptr<RdpFrameWakeup> m_frameWakeup;
    FreeRdpProcess::State m_state = FreeRdpProcess::State::Idle;
    FrameBuffer m_frame;
    uint64_t m_frameGeneration = 0;
    QString m_overlayText;
    std::function<void(FreeRdpProcess::State)> m_stateChanged;
    RdpKeyboardInputRouter m_keyboardRouter;
    RdpSessionMouseState m_mouseState;
    RdpResizeBurstTracker m_resizeBurstTracker;
    // Scale last sent with start/resize; a change alone (dragging to a
    // different-DPI monitor at the same physical size) must re-send the
    // monitor layout, which the size-only burst tracker would suppress.
    int m_lastSentScalePercent = 0;
    QPointer<QWindow> m_screenChangeWindow;
    RdpResolutionRecovery m_resolutionRecovery;
    QTimer *m_mouseMoveTimer = nullptr;
    QTimer *m_resizeTimer = nullptr;
    QTimer *m_recoveryTimer = nullptr;
    // Refreshes the connecting overlay's elapsed-seconds readout.
    QTimer *m_connectElapsedTimer = nullptr;
    std::chrono::steady_clock::time_point m_connectStartedAt{};
    bool m_reconnecting = false;
    // A reconnect this widget started before the previous attempt reached
    // Running. It only settles the overlay; whether a resume may start
    // another attempt is shouldAutoReconnect()'s to say (see RdpSessionAutoReconnect.h).
    bool m_reconnectInFlight = false;
    // Input forwarding is closed while the process is being stopped: the
    // stop path can pump messages (clipboard/OLE teardown), and an input
    // event delivered in that window must not reach the half-torn-down
    // session. Reopened by the next connectToHost().
    bool m_inputSuspended = false;
    rdp::session_view::FrameGateState m_frameGate;
    RdpRemoteCursorState m_remoteCursor;
};
