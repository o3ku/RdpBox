#include "qtui/QtRdpSessionWidget.h"

#include "qtui/QtRdpKeyboardInput.h"
#include "common/rdp/FreeRdpProcessNative.h"
#include "common/rdp/FrameBufferMemory.h"
#include "common/rdp/FrameRetentionPolicy.h"
#include "common/rdp/RdpCursorClassifier.h"
#include "common/rdp/RdpDisplayScale.h"
#include "common/rdp/RdpFrameDirtyCopy.h"
#include "common/rdp/RdpInputEventUtil.h"
#include "common/rdp/RdpInputModifiers.h"
#include "common/rdp/RdpKeyboardPhysicalProbing.h"
#include "common/rdp/RdpReconnectInteraction.h"
#include "common/rdp/RdpSessionAutoReconnect.h"
#include "common/rdp/RdpSessionViewBehavior.h"

#include <QEvent>
#include <QFocusEvent>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QRegion>
#include <QResizeEvent>
#include <QScreen>
#include <QTimer>
#include <QSharedPointer>
#include <QApplication>

#include <QWheelEvent>
#include <QWindow>

#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#else
#include "common/rdp/RdpWinKeyCodes.h"
#endif

namespace
{
constexpr int kMouseMoveTimerIntervalMs = 16;
constexpr int kResizeTimerIntervalMs = 200;
constexpr int kRecoveryTimerIntervalMs = 2500;

// The plain overlay states render through tr() here; the composed texts
// (connect-sequence list, humanized disconnect error) still come from the
// common layer in English until it returns keys instead of sentences.
QString stateText(FreeRdpProcess::State state, bool reconnecting)
{
    switch (state) {
    case FreeRdpProcess::State::Starting:
        return reconnecting
            ? QCoreApplication::translate("QtRdpSessionWidget", "Reconnecting...")
            : QCoreApplication::translate("QtRdpSessionWidget", "Connecting...");
    case FreeRdpProcess::State::Running:
        return QString();
    case FreeRdpProcess::State::Idle:
    case FreeRdpProcess::State::Finished:
        break;
    }
    return QCoreApplication::translate("QtRdpSessionWidget",
                                       "Disconnected - Click to Reconnect");
}

MouseButton mouseButtonFromQt(Qt::MouseButton button)
{
    switch (button) {
    case Qt::LeftButton:
        return MouseButton::Left;
    case Qt::RightButton:
        return MouseButton::Right;
    case Qt::MiddleButton:
        return MouseButton::Middle;
    case Qt::BackButton:
        return MouseButton::Back;
    case Qt::ForwardButton:
        return MouseButton::Forward;
    default:
        return MouseButton::None;
    }
}

Qt::CursorShape cursorShapeFromKind(CursorKind kind)
{
    switch (kind) {
    case CursorKind::Hidden:
        return Qt::BlankCursor;
    case CursorKind::IBeam:
        return Qt::IBeamCursor;
    case CursorKind::Cross:
        return Qt::CrossCursor;
    case CursorKind::Wait:
        return Qt::WaitCursor;
    case CursorKind::AppStarting:
        return Qt::BusyCursor;
    case CursorKind::Hand:
        return Qt::PointingHandCursor;
    case CursorKind::SizeWE:
        return Qt::SizeHorCursor;
    case CursorKind::SizeNS:
        return Qt::SizeVerCursor;
    case CursorKind::SizeNWSE:
        return Qt::SizeFDiagCursor;
    case CursorKind::SizeNESW:
        return Qt::SizeBDiagCursor;
    case CursorKind::SizeAll:
        return Qt::SizeAllCursor;
    case CursorKind::Arrow:
    case CursorKind::Custom:
        return Qt::ArrowCursor;
    }
    return Qt::ArrowCursor;
}

std::uint32_t keyMessageFromQtEvent(const QKeyEvent *event, bool down)
{
    const unsigned int virtualKey = static_cast<unsigned int>(event->nativeVirtualKey());
    const bool altContext = virtualKey == VK_MENU
        || virtualKey == VK_LMENU
        || virtualKey == VK_RMENU
        || (rdp::physical_keyboard::physicalKeyboardState().modifiers & ModifierAlt) != 0;
    if (down)
        return altContext ? WM_SYSKEYDOWN : WM_KEYDOWN;
    return altContext ? WM_SYSKEYUP : WM_KEYUP;
}

bool shouldSuppressTextInputMessage(UINT message)
{
    return message == WM_IME_SETCONTEXT
        || message == WM_IME_STARTCOMPOSITION
        || message == WM_IME_COMPOSITION
        || message == WM_IME_ENDCOMPOSITION
        || message == WM_IME_NOTIFY
        || message == WM_IME_CHAR
        || message == WM_CHAR
        || message == WM_SYSCHAR
        || message == WM_UNICHAR
        || message == WM_DEADCHAR
        || message == WM_SYSDEADCHAR;
}
}

QtRdpSessionWidget::QtRdpSessionWidget(Profile profile, bool consoleSession, QWidget *parent)
    : QWidget(parent),
      m_profile(std::move(profile)),
      m_consoleSession(consoleSession),
      m_process(std::make_shared<FreeRdpProcess>()),
      m_overlayText(stateText(FreeRdpProcess::State::Idle, false))
{
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_InputMethodEnabled, false);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    m_mouseMoveTimer = new QTimer(this);
    m_mouseMoveTimer->setInterval(kMouseMoveTimerIntervalMs);
    connect(m_mouseMoveTimer, &QTimer::timeout, this, [this]() {
        handleMouseMoveTimer();
    });
    m_resizeTimer = new QTimer(this);
    m_resizeTimer->setInterval(kResizeTimerIntervalMs);
    connect(m_resizeTimer, &QTimer::timeout, this, [this]() {
        handleResizeTimer();
    });
    m_recoveryTimer = new QTimer(this);
    m_recoveryTimer->setInterval(kRecoveryTimerIntervalMs);
    m_recoveryTimer->setSingleShot(true);
    connect(m_recoveryTimer, &QTimer::timeout, this, [this]() {
        handleRecoveryTimer();
    });
    m_connectElapsedTimer = new QTimer(this);
    m_connectElapsedTimer->setInterval(1000);
    connect(m_connectElapsedTimer, &QTimer::timeout, this, [this]() {
        if (!m_connectSequenceActive) {
            m_connectElapsedTimer->stop();
            return;
        }
        const int elapsed = static_cast<int>(
            std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - m_connectStartedAt)
                .count());
        m_overlayText = QString::fromStdWString(m_sequence.overlayText(elapsed));
        update();
    });
    bindProcessCallbacks();
}

QtRdpSessionWidget::~QtRdpSessionWidget()
{
    rdp::session_view_input::clearKeyboardTarget(this);
    stopProcess(false, /*closing=*/true);
}

void QtRdpSessionWidget::connectToHost()
{
    if (!m_process)
        return;

    m_sequence.reset(m_profile, m_consoleSession);
    if (const auto *candidate = prepareCandidate())
        startCandidate(*candidate);
}

const rdp::ConnectCandidate *QtRdpSessionWidget::prepareCandidate()
{
    // Retire the old callbacks and worker before binding the next address.
    // Keep the sequence snapshot, but not the failed process's state or error.
    stopProcess();
    m_process = std::make_shared<FreeRdpProcess>();
    m_connectSequenceActive = m_sequence.current() != nullptr;
    m_reconnectInFlight = false;
    m_frameGate.waitingForFirstContentFrame = true;
    m_frameGate.active = true;
    m_frameGeneration = 0;
    m_frame = {};
    bindProcessCallbacks();
    if (!m_connectSequenceActive)
        return nullptr;

    m_sequence.markConnecting();
    updateState(FreeRdpProcess::State::Starting);
    m_connectStartedAt = std::chrono::steady_clock::now();
    m_overlayText = QString::fromStdWString(m_sequence.overlayText(0));
    if (m_connectElapsedTimer)
        m_connectElapsedTimer->start();
    return m_sequence.current();
}

void QtRdpSessionWidget::startCandidate(const rdp::ConnectCandidate &candidate)
{
    const SizeI size = reportedViewSize();
    m_lastSentScalePercent = desktopScalePercent();
    m_process->setFrameVisible(isVisible());
    m_process->start(candidate.host,
                     candidate.port,
                     m_sequence.settings().username,
                     m_sequence.settings().password,
                     size.width,
                     size.height,
                     m_sequence.currentConnectTimeoutMs(),
                     m_sequence.settings().consoleSession,
                     m_lastSentScalePercent);
}

void QtRdpSessionWidget::reconnect()
{
    // Nothing reconnects on its own any more (see RdpSessionAutoReconnect.h):
    // every attempt that gets here was driven by the user - a click, or a resume.
    m_reconnecting = true;
    connectToHost();
}

void QtRdpSessionWidget::handleHostResume(bool autoReconnect)
{
    if (!m_profile.isValid())
        return;

    if (autoReconnect) {
        // A resume brings a session back, so it starts a handshake - but not
        // over one that is still on its way, which is what made a single
        // outage roll into a loop.
        if (shouldAutoReconnect(true, m_process != nullptr, isConnected())) {
            m_reconnectInFlight = true;
            reconnect();
        }
        return;
    }

    // Inactive tab: nothing reconnects over this attempt, so it does not
    // need the synchronous grace that protects a reconnect from a late
    // logon. Retire it in the background instead of freezing the window for
    // one grace per inactive tab after resume.
    stopProcess(true, false, /*asyncStop=*/true);
}

void QtRdpSessionWidget::handleBecameVisible()
{
    setFocus(Qt::OtherFocusReason);
    // This pane is the one on screen again, so the window cursor is its own.
    applyRemoteCursor();
    if (m_process && m_process->state() == FreeRdpProcess::State::Running)
        updateCursor();
}

bool QtRdpSessionWidget::isConnected() const
{
    return m_state == FreeRdpProcess::State::Running;
}

FreeRdpProcess::State QtRdpSessionWidget::state() const
{
    return m_state;
}

FreeRdpProcess::ConnectionInfo QtRdpSessionWidget::connectionInfo() const
{
    return m_process ? m_process->connectionInfo() : FreeRdpProcess::ConnectionInfo{};
}

void QtRdpSessionWidget::setStateChangedCallback(std::function<void(FreeRdpProcess::State)> callback)
{
    m_stateChanged = std::move(callback);
}

bool QtRdpSessionWidget::event(QEvent *event)
{
    // Every path that can drop the grab ends here too: UngrabMouse for a plain
    // release, but a deactivated or hidden window is never told about it, and
    // the remote button would stay pressed.
    if (event) {
        if (m_process && (event->type() == QEvent::Show || event->type() == QEvent::Hide)) {
            const bool visible = event->type() == QEvent::Show;
            m_process->setFrameVisible(visible);
            // A hidden live tab must not pin a full-size displayed frame;
            // the restore snapshot repaints it on return. A finished
            // session's frame is the disconnected backdrop and stays.
            const bool sessionLive = m_process->state() == FreeRdpProcess::State::Running
                || m_process->state() == FreeRdpProcess::State::Starting;
            if (rdp::session_view::frameRetentionOnVisibilityChange(visible, sessionLive)
                == rdp::session_view::FrameRetention::ReleaseDisplayedFrame)
                FrameBufferMemory::release(m_frame);
        }
        if (event->type() == QEvent::Show && windowHandle()
            && m_screenChangeWindow != windowHandle()) {
            // Moving to a different-DPI monitor may not resize the pane
            // logically; the scale change still has to reach the session.
            m_screenChangeWindow = windowHandle();
            connect(windowHandle(), &QWindow::screenChanged, this,
                    [this](QScreen *) { requestResize(); });
        }
        switch (event->type()) {
        case QEvent::UngrabMouse:
        case QEvent::WindowDeactivate:
        case QEvent::Hide:
            releasePressedMouseButtons();
            // Another window (or no window at all) shows the cursor now, so
            // this pane's session cursor has to be put back when it is its own
            // again. A grab release is not a focus change though: Qt hands it
            // over after the pointer already came home, and it must not take a
            // pending state the focus that just came back has cleared.
            if (event->type() != QEvent::UngrabMouse
                || !sessionOwnsWindowFocus())
                m_remoteCursor.noteReleased();
            break;
        default:
            break;
        }
    }

    // Reserved main-window shortcuts (new/open connection) must keep firing
    // while a session holds the focus: ShortcutOverride's accept() would
    // suppress the QShortcut and swallow the chord into the remote session,
    // the opposite of the MFC pane's PassThrough behaviour.

    return QWidget::event(event);
}

bool QtRdpSessionWidget::nativeEvent(const QByteArray &eventType, void *message, long *result)
{
#ifndef _WIN32
    static_cast<void>(eventType);
    static_cast<void>(message);
    static_cast<void>(result);
    return QWidget::nativeEvent(eventType, message, result);
#else
    static_cast<void>(eventType);

    auto *nativeMessage = static_cast<MSG *>(message);
    if (!nativeMessage)
        return false;

    if (nativeMessage->message == WM_MOUSEACTIVATE) {
        setFocus(Qt::MouseFocusReason);
        if (result)
            *result = MA_ACTIVATE;
        return true;
    }

    if (shouldSuppressTextInputMessage(nativeMessage->message)) {
        if (result)
            *result = 0;
        return true;
    }

    return false;
#endif // _WIN32
}

void QtRdpSessionWidget::paintEvent(QPaintEvent *event)
{
    static_cast<void>(event);

    QPainter painter(this);

    // The frame stretches over the whole rect, so the background fill is
    // only needed before the first frame arrives; filling every paint
    // costs a full-window pass per frame for nothing.
    if (m_frame.empty())
        painter.fillRect(rect(), QColor(17, 24, 39));
    else {
        QImage image(m_frame.pixels.data(),
                     m_frame.width,
                     m_frame.height,
                     m_frame.stride,
                     QImage::Format_ARGB32);
        painter.drawImage(rect(), image);
    }

    if (!m_overlayText.isEmpty()) {
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        painter.setPen(QColor(226, 232, 240));
        painter.drawText(rect(), Qt::AlignCenter, m_overlayText);
    }
}

void QtRdpSessionWidget::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    requestResize();
}

void QtRdpSessionWidget::mouseMoveEvent(QMouseEvent *event)
{
    const PointI pointerPoint = pointFromMouseEvent(event);
    m_mouseState.notePointerPosition(pointerPoint);
    const unsigned int mouseFlags = mouseFlagsFromEvent(event);
    if (rdp::shouldSynchronizeModifiersForMouseMove(mouseFlags))
        syncMouseModifiers(mouseFlags);
    // A session cursor that something else overwrote while the pointer was
    // away comes back on the first movement, not only on the next cursor
    // update the server happens to send.
    applyRemoteCursor();
    if (!m_process || m_inputSuspended || !shouldForwardMouseMove())
        return;

    const auto immediate = m_mouseState.onPointerMove(pointerPoint);
    if (immediate)
        m_process->sendMouseMove(*immediate, reportedViewSize());

    if (m_mouseMoveTimer && !m_mouseMoveTimer->isActive())
        m_mouseMoveTimer->start();
}

void QtRdpSessionWidget::mousePressEvent(QMouseEvent *event)
{
    setFocus(Qt::MouseFocusReason);
    if (event && event->button() == Qt::LeftButton) {
        const bool processFinished = m_process
            && m_process->state() == FreeRdpProcess::State::Finished;
        // A click is always honoured, including while an automatic reconnect
        // this pane started is still in flight.
        if (shouldReconnectOnPointerDown(m_profile.isValid(),
                                         isConnected(),
                                         m_process != nullptr,
                                         processFinished,
                                         m_frameGate.resolutionUpdatePending)) {
            reconnect();
            event->accept();
            return;
        }
    }
    flushPendingMouseMove();
    sendMouseButton(event, true);
}

void QtRdpSessionWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    mousePressEvent(event);
}

void QtRdpSessionWidget::mouseReleaseEvent(QMouseEvent *event)
{
    flushPendingMouseMove();
    sendMouseButton(event, false);
}

void QtRdpSessionWidget::wheelEvent(QWheelEvent *event)
{
    if (!m_process || m_inputSuspended)
        return;

    flushPendingMouseMove();
    const QPoint position = event->position().toPoint();
    const PointI physical = rdp::display_scale::physicalPointForLogical(
        PointI{position.x(), position.y()}, devicePixelRatioF());
    m_mouseState.notePointerPosition(physical);
    unsigned int mouseFlags = ModifierNone;
    if ((event->modifiers() & Qt::ControlModifier) != 0)
        mouseFlags |= MK_CONTROL;
    if ((event->modifiers() & Qt::ShiftModifier) != 0)
        mouseFlags |= MK_SHIFT;
    syncMouseModifiers(mouseFlags);
    const QPoint delta = event->angleDelta();
    m_process->sendWheel(PointI{delta.x(), delta.y()}, physical, reportedViewSize());
}

void QtRdpSessionWidget::keyPressEvent(QKeyEvent *event)
{
    sendKeyEvent(event, true);
}

void QtRdpSessionWidget::keyReleaseEvent(QKeyEvent *event)
{
    sendKeyEvent(event, false);
}

void QtRdpSessionWidget::focusInEvent(QFocusEvent *event)
{
    QWidget::focusInEvent(event);
    rdp::session_view_input::setKeyboardTarget(this);
    if (m_process && !m_inputSuspended)
        m_process->sendFocusIn();
    releaseAllPressedKeys();
    // Focus coming home is the cursor coming back, and re-reading the session is
    // how it comes back: the session is the source, not whatever was left over.
    updateCursor();
}

void QtRdpSessionWidget::focusOutEvent(QFocusEvent *event)
{
    QWidget::focusOutEvent(event);
    rdp::session_view_input::clearKeyboardTarget(this);
    releasePressedMouseButtons();
    flushPendingMouseMove();
    releaseAllPressedKeys();
    // Whatever shows the cursor now is not this pane: the session cursor has
    // to be put back when focus comes home. UngrabMouse can come after the
    // deactivation, which would take a state this call just set back off.
    m_remoteCursor.noteReleased();
}

void QtRdpSessionWidget::bindProcessCallbacks()
{
    if (!m_process)
        return;

    if (m_frameWakeup)
        m_frameWakeup->close();
    const auto wakeup = std::make_shared<RdpFrameWakeup>();
    m_frameWakeup = wakeup;
    std::weak_ptr<FreeRdpProcess> weakProcess = m_process;
    m_process->setStateChangedCallback([this, weakProcess, wakeup](FreeRdpProcess::State state) {
        QMetaObject::invokeMethod(this, [this, weakProcess, wakeup, state]() {
            if (!wakeup->isOpen() || wakeup != m_frameWakeup || weakProcess.lock() != m_process)
                return;
            if (const auto *next = updateState(state))
                startCandidate(*next);
        }, Qt::QueuedConnection);
    });
    m_process->setFrameUpdatedCallback([this, weakProcess, wakeup]() {
        if (!wakeup->request())
            return;
        if (!QMetaObject::invokeMethod(this, [this, weakProcess, wakeup]() {
            if (!wakeup->beginProcessing() || wakeup != m_frameWakeup
                || weakProcess.lock() != m_process)
                return;
            consumeFrame();
        }, Qt::QueuedConnection))
            wakeup->close();
    });
    m_process->setDesktopResizedCallback([this, weakProcess, wakeup](const SizeI &) {
        QMetaObject::invokeMethod(this, [this, weakProcess, wakeup]() {
            if (!wakeup->isOpen() || wakeup != m_frameWakeup || weakProcess.lock() != m_process)
                return;
            requestResize();
        }, Qt::QueuedConnection);
    });
    m_process->setCursorUpdatedCallback([this, weakProcess, wakeup]() {
        QMetaObject::invokeMethod(this, [this, weakProcess, wakeup]() {
            if (!wakeup->isOpen() || wakeup != m_frameWakeup || weakProcess.lock() != m_process)
                return;
            updateCursor();
        }, Qt::QueuedConnection);
    });
}

void QtRdpSessionWidget::clearProcessCallbacks()
{
    if (m_frameWakeup)
        m_frameWakeup->close();
    if (!m_process)
        return;

    m_process->setStateChangedCallback({});
    m_process->setFrameUpdatedCallback({});
    m_process->setDesktopResizedCallback({});
    m_process->setCursorUpdatedCallback({});
}

void QtRdpSessionWidget::stopProcess(bool showDisconnectedOverlay, bool closing, bool asyncStop)
{
    m_connectSequenceActive = false;
    if (m_connectElapsedTimer)
        m_connectElapsedTimer->stop();
    if (!m_process)
        return;

    releasePressedMouseButtons();
    releaseAllPressedKeys();
    flushPendingMouseMove();
    clearProcessCallbacks();
    if (m_mouseMoveTimer)
        m_mouseMoveTimer->stop();
    m_mouseState.reset();
    if (m_resizeTimer)
        m_resizeTimer->stop();
    m_resizeBurstTracker.reset();
    m_resolutionRecovery.reset();
    if (m_recoveryTimer)
        m_recoveryTimer->stop();
    m_frameGate.resolutionUpdatePending = false;
    m_frameGate.waitingForFirstContentFrame = false;
    m_frameGate.active = false;
    m_frameGate.remaining = 0;
    m_keyboardRouter.reset();
    m_remoteCursor.reset();
    unsetCursor();
    if (closing || asyncStop) {
        const std::string lastError = m_process->lastDisconnectError();
        FreeRdpProcess::closeAsync(std::move(m_process));
        if (asyncStop && showDisconnectedOverlay) {
            updateState(FreeRdpProcess::State::Finished);
            if (!lastError.empty()) {
                m_overlayText =
                    QString::fromStdWString(rdp::session_view::finishedOverlayText(lastError));
                update();
            }
        }
        return;
    }
    // Close input forwarding before the teardown that can pump messages:
    // an input event delivered through that pump must not reach the session
    // behind this point.
    m_inputSuspended = true;
    // stop() may block for the worker's grace without pumping messages; a
    // WH_KEYBOARD_LL on this thread would stall every key on the desktop
    // while it waits, so the hook comes down first.
    rdp::session_view_input::suspendKeyboardHookForBlockingCall();
    m_process->stop();
    // stop() has returned: the session is swapped out and submit()
    // drops input on its own from here, so input forwarding reopens.
    m_inputSuspended = false;
    // A background address switch does not give the focused tab another FocusIn.
    auto *focused = qobject_cast<QtRdpSessionWidget *>(QApplication::focusWidget());
    if (focused && rdp::session_view_input::isKeyboardTarget(focused))
        rdp::session_view_input::setKeyboardTarget(focused);
    if (showDisconnectedOverlay)
        updateState(FreeRdpProcess::State::Finished);
}

const rdp::ConnectCandidate *QtRdpSessionWidget::updateState(FreeRdpProcess::State state)
{
    // A failed address is not a disconnected session. Record its error before
    // retiring the process, and never publish its Finished over the new Starting.
    if (state == FreeRdpProcess::State::Finished && m_connectSequenceActive && m_process
        && m_sequence.noteFailure(m_process->lastDisconnectError()))
        return prepareCandidate();

    m_state = state;
    m_overlayText = stateText(state, m_reconnecting);
    if (m_connectSequenceActive && (state == FreeRdpProcess::State::Starting || state == FreeRdpProcess::State::Finished))
        m_overlayText = QString::fromStdWString(m_sequence.overlayText());
    if (state == FreeRdpProcess::State::Finished && m_process && !m_connectSequenceActive) {
        // Nothing retries itself any more (see RdpSessionAutoReconnect.h), so
        // the overlay always names the reason the session ended.
        const std::string error = m_process->lastDisconnectError();
        if (!error.empty())
            m_overlayText = QString::fromStdWString(rdp::session_view::finishedOverlayText(error));
    }
    if (state == FreeRdpProcess::State::Running || state == FreeRdpProcess::State::Finished) {
        m_reconnectInFlight = false;
        m_reconnecting = false;
        m_connectSequenceActive = false;
        if (m_connectElapsedTimer)
            m_connectElapsedTimer->stop();
    }
    if (state == FreeRdpProcess::State::Running) {
        m_sequence.noteConnected();
        if (m_process && m_frameGate.active) {
            const auto info = m_process->connectionInfo();
            m_frameGate.remaining =
                rdp::session_view::initialFrameDiscardCount(!info.codecName.empty());
        }
        m_keyboardRouter.reset();
        m_mouseState.resetPendingMove();
        if (m_mouseMoveTimer)
            m_mouseMoveTimer->stop();
        m_resizeBurstTracker.reset();
        if (m_resizeTimer)
            m_resizeTimer->stop();
        m_resolutionRecovery.reset();
        syncRecoveryTimer();
    } else if (state == FreeRdpProcess::State::Finished) {
        if (m_frameWakeup)
            m_frameWakeup->close();
        m_remoteCursor.reset();
        unsetCursor();
        m_mouseState.resetPendingMove();
        if (m_mouseMoveTimer)
            m_mouseMoveTimer->stop();
        m_resizeBurstTracker.reset();
        if (m_resizeTimer)
            m_resizeTimer->stop();
        m_resolutionRecovery.reset();
        if (m_recoveryTimer)
            m_recoveryTimer->stop();
        m_frameGate.resolutionUpdatePending = false;
        m_frameGate.waitingForFirstContentFrame = false;
        m_frameGate.active = false;
        m_frameGate.remaining = 0;
    }
    if (m_stateChanged)
        m_stateChanged(state);
    update();
    return nullptr;
}

void QtRdpSessionWidget::consumeFrame()
{
    if (!m_process)
        return;

    rdp::session_view::FrameArrivalDecision frameDecision;
    std::vector<RECT> damage;
    if (m_process->consumeFrameIfNewer(m_frameGeneration, m_frame, m_frameGate, frameDecision, damage)) {
        const bool hadOverlay = !m_overlayText.isEmpty();
        if (m_reconnectInFlight) {
            // The re-established session is alive and what is on screen is
            // real again. A pane hidden in a background tab reaches Running
            // without a visible surface, so content is what proves it survived.
            m_reconnectInFlight = false;
            if (!m_frame.empty())
                m_overlayText.clear();
        }

        if (frameDecision.hideOverlay && !m_frame.empty())
            m_overlayText.clear();
        if (m_resolutionRecovery.active())
            m_resolutionRecovery.onFrameProgress(frameDecision.resolutionFrameProgress);
        syncRecoveryTimer();
        if (hadOverlay && m_overlayText.isEmpty()) {
            update();
        } else if (frameDecision.renderFrame) {
            QRegion region;
            const SizeI view = viewSize(); // logical: damage -> widget rects
            for (const RECT &rect : damage) {
                const auto area = rdp::session_view::frameRectInView(rect, {m_frame.width, m_frame.height}, view);
                region += QRect(area.left, area.top, area.right - area.left, area.bottom - area.top);
            }
            if (region.isEmpty())
                update();
            else
                update(region);
        }
    }
}

void QtRdpSessionWidget::updateCursor()
{
    if (!m_process || m_inputSuspended
        || m_process->state() != FreeRdpProcess::State::Running
        || m_state != FreeRdpProcess::State::Running)
        return;

    CursorInfo cursor = m_process->cursor();
    // Setting a widget cursor is also what makes Qt re-assert it, so a cursor
    // that is only remembered (hidden or unfocused pane) stays unset: the
    // re-assert would put it on whatever window the pointer is over. What is
    // set while the pane owns the input is every shape the session asks for,
    // hidden included; the remembered ones come back through applyRemoteCursor().
    const bool applied = sessionOwnsWindowFocus();
    if (applied)
        setSessionCursor(cursor);
    m_remoteCursor.adopt(RdpCursorClassifier::cursorInfoForState(cursor), applied);
    destroyCursorInfo(cursor);
}

// The session cursor as pixels: the duplicated HCURSOR is converted to a
// QCursor so every remote shape (I-beam, hand, resize ...) shows exactly as
// the server drew it instead of collapsing into a plain arrow.
void QtRdpSessionWidget::setSessionCursor(const CursorInfo &cursor)
{
#ifdef _WIN32
    // Color cursors (the common RDP case) carry their exact pixels in
    // hbmColor; monochrome cursors would need the stacked AND/XOR mask
    // combined by hand, so those fall back to a stock shape.
    if (cursor.handle && cursor.kind != CursorKind::Hidden) {
        ICONINFO iconInfo = {};
        if (GetIconInfo(cursor.handle, &iconInfo) && iconInfo.hbmColor) {
            BITMAP bitmap = {};
            const bool sized = GetObject(iconInfo.hbmColor, sizeof(bitmap), &bitmap) == sizeof(bitmap)
                && bitmap.bmWidth > 0 && bitmap.bmHeight > 0;
            QImage pixels;
            if (sized) {
                BITMAPV5HEADER header = {};
                header.bV5Size = sizeof(header);
                header.bV5Width = bitmap.bmWidth;
                header.bV5Height = -bitmap.bmHeight; // top-down
                header.bV5Planes = 1;
                header.bV5BitCount = 32;
                header.bV5Compression = BI_BITFIELDS;
                header.bV5RedMask = 0x00FF0000;
                header.bV5GreenMask = 0x0000FF00;
                header.bV5BlueMask = 0x000000FF;
                header.bV5AlphaMask = 0xFF000000;

                HDC screenDc = GetDC(nullptr);
                if (screenDc) {
                    std::vector<unsigned char> bits(static_cast<std::size_t>(bitmap.bmWidth)
                                                    * static_cast<std::size_t>(bitmap.bmHeight) * 4u);
                    const int lines = GetDIBits(screenDc, iconInfo.hbmColor, 0, bitmap.bmHeight,
                                                bits.data(), reinterpret_cast<BITMAPINFO *>(&header),
                                                DIB_RGB_COLORS);
                    ReleaseDC(nullptr, screenDc);
                    if (lines == bitmap.bmHeight) {
                        pixels = QImage(bits.data(), bitmap.bmWidth, bitmap.bmHeight,
                                        bitmap.bmWidth * 4, QImage::Format_ARGB32).copy();
                    }
                }
            }
            DeleteObject(iconInfo.hbmColor);
            if (iconInfo.hbmMask)
                DeleteObject(iconInfo.hbmMask);
            if (!pixels.isNull()) {
                // Cursor pixels arrive at the desktop's physical scale;
                // tagging the pixmap with the ratio keeps its logical
                // size (and hotspot) matching the local cursor size.
                QPixmap pixmap = QPixmap::fromImage(pixels);
                pixmap.setDevicePixelRatio(devicePixelRatioF());
                const PointI hotspot = rdp::display_scale::physicalPointForLogical(
                    PointI{static_cast<int>(iconInfo.xHotspot),
                           static_cast<int>(iconInfo.yHotspot)},
                    devicePixelRatioF() > 0 ? 1.0 / devicePixelRatioF() : 1.0);
                setCursor(QCursor(pixmap, hotspot.x, hotspot.y));
                return;
            }
        } else {
            // GetIconInfo failed or a monochrome cursor: clean up what it gave.
            if (iconInfo.hbmColor)
                DeleteObject(iconInfo.hbmColor);
            if (iconInfo.hbmMask)
                DeleteObject(iconInfo.hbmMask);
        }
    }
#endif
    setCursor(cursorShapeFromKind(cursor.kind));
}

void QtRdpSessionWidget::applyRemoteCursor()
{
    // Whatever ended the session normally clears the state on its way out;
    // this covers an abandoned one, where no state message ever arrives.
    if (!m_process || m_process->state() != FreeRdpProcess::State::Running)
        return;

    // A pane in a background tab is not what the pointer is over: leave the
    // cursor alone and put it back once it is on screen again.
    if (!sessionOwnsWindowFocus())
        return;

    CursorInfo cursor;
    if (!m_remoteCursor.needsApply() || !m_remoteCursor.cursorToApply(cursor))
        return;
    setSessionCursor(cursor);
    m_remoteCursor.noteApplied();
}

bool QtRdpSessionWidget::sessionOwnsWindowFocus() const
{
    // Hover drives the remote pointer only for the pane that owns the input. It
    // is also the way back in after the pointer was released (another
    // application took the grab, the window was deactivated), which does not
    // always arrive as QEvent::UngrabMouse - and it is what tells a background
    // tab apart from the visible one: a hidden pane keeps whatever focus state
    // it remembers.
    //
    // A pane inside its own window owns the input as soon as the click landed
    // in it: Windows hands the focus over before the event travels, but a
    // frameless child widget does not always see that as focus yet, and
    // dropping the hover there leaves the remote pointer stuck.
    return hasFocus() || (isActiveWindow() && underMouse());
}

void QtRdpSessionWidget::beginResolutionUpdate()
{
    m_frameGate.resolutionUpdatePending = true;
    m_frameGate.active = true;
    m_frameGate.remaining = rdp::session_view::initialFrameDiscardCount(true);
    m_resolutionRecovery.begin(isConnected());
    syncRecoveryTimer();
    m_overlayText = QCoreApplication::translate("QtRdpSessionWidget", "Reconnecting...");
    update();
}

void QtRdpSessionWidget::syncRecoveryTimer()
{
    if (!m_recoveryTimer)
        return;

    if (m_resolutionRecovery.active()) {
        if (!m_recoveryTimer->isActive())
            m_recoveryTimer->start();
    } else {
        m_recoveryTimer->stop();
    }
}

void QtRdpSessionWidget::handleRecoveryTimer()
{
    // The timer outlives the handshake it was started for, and both things that
    // arm it belong to a live session: a resume, and a resize the remote
    // desktop refused. Neither is a lost connection - what the session reports
    // ends it - so a deadline that passes here must not handshake again. The
    // way back from a session that really died is the pointer-down path, which
    // the user drives.
    m_resolutionRecovery.reset();
    syncRecoveryTimer();
}

void QtRdpSessionWidget::requestResize()
{
    if (!m_process || m_state != FreeRdpProcess::State::Running || width() <= 0 || height() <= 0)
        return;

    const SizeI size = reportedViewSize();
    if (m_lastSentScalePercent != 0 && desktopScalePercent() != m_lastSentScalePercent)
        m_resizeBurstTracker.reset(); // scale-only change still re-sends
    if (m_resizeBurstTracker.onResize(size) && m_resizeTimer)
        m_resizeTimer->start(); // trailing debounce: the tick sends
}

void QtRdpSessionWidget::handleResizeTimer()
{
    if (!m_process || m_state != FreeRdpProcess::State::Running) {
        if (m_resizeTimer)
            m_resizeTimer->stop();
        m_resizeBurstTracker.reset();
        return;
    }

    SizeI requested{};
    if (m_resizeBurstTracker.onTimeout(reportedViewSize(), requested)) {
        beginResolutionUpdate();
        m_lastSentScalePercent = desktopScalePercent();
        m_process->requestResize(requested, m_lastSentScalePercent);
        return;
    }

    if (m_resizeTimer)
        m_resizeTimer->stop();
}

void QtRdpSessionWidget::flushPendingMouseMove()
{
    if (!m_process || m_inputSuspended) {
        if (m_mouseMoveTimer)
            m_mouseMoveTimer->stop();
        m_mouseState.resetPendingMove();
        return;
    }

    const auto pending = m_mouseState.flushPendingPointerMove();
    if (pending)
        m_process->sendMouseMove(*pending, reportedViewSize());

    if (m_mouseMoveTimer)
        m_mouseMoveTimer->stop();
}

void QtRdpSessionWidget::handleMouseMoveTimer()
{
    if (!m_process || m_inputSuspended) {
        if (m_mouseMoveTimer)
            m_mouseMoveTimer->stop();
        m_mouseState.resetPendingMove();
        return;
    }

    const auto pending = m_mouseState.onPointerMoveTimer();
    if (pending) {
        m_process->sendMouseMove(*pending, reportedViewSize());
        return;
    }

    if (m_mouseMoveTimer)
        m_mouseMoveTimer->stop();
}

SizeI QtRdpSessionWidget::reportedViewSize() const
{
    // Same rule as the frame path: only a laid-out pane has a size to report,
    // and rounding a hidden one's stray size would scale the pointer wrong.
    if (width() <= 0 || height() <= 0)
        return SizeI{};
    return rdp::display_scale::physicalSizeForLogical(viewSize(), devicePixelRatioF());
}

int QtRdpSessionWidget::desktopScalePercent() const
{
    return rdp::display_scale::normalizedDesktopScalePercent(
        qRound(devicePixelRatioF() * 100.0));
}

SizeI QtRdpSessionWidget::viewSize() const
{
    return SizeI{std::max(width(), 1), std::max(height(), 1)};
}

PointI QtRdpSessionWidget::pointFromMouseEvent(const QMouseEvent *event) const
{
    if (!event)
        return {};

    const QPoint pos = event->pos();
    return rdp::display_scale::physicalPointForLogical(
        PointI{pos.x(), pos.y()}, devicePixelRatioF());
}

unsigned int QtRdpSessionWidget::mouseFlagsFromEvent(const QMouseEvent *event) const
{
    if (!event)
        return 0;

    unsigned int flags = 0;
    if ((event->modifiers() & Qt::ControlModifier) != 0)
        flags |= MK_CONTROL;
    if ((event->modifiers() & Qt::ShiftModifier) != 0)
        flags |= MK_SHIFT;
    if ((event->buttons() & Qt::LeftButton) != 0)
        flags |= MK_LBUTTON;
    if ((event->buttons() & Qt::RightButton) != 0)
        flags |= MK_RBUTTON;
    if ((event->buttons() & Qt::MiddleButton) != 0)
        flags |= MK_MBUTTON;
    if ((event->buttons() & Qt::BackButton) != 0)
        flags |= MK_XBUTTON1;
    if ((event->buttons() & Qt::ForwardButton) != 0)
        flags |= MK_XBUTTON2;
    return flags;
}

void QtRdpSessionWidget::syncMouseModifiers(unsigned int mouseFlags)
{
    if (!m_process)
        return;

    sendKeyboardActions(m_keyboardRouter.synchronizeMouseModifiers(
        mouseFlags,
        rdp::physical_keyboard::physicalKeyboardState(),
        hasFocus()));
}

void QtRdpSessionWidget::sendMouseButton(QMouseEvent *event, bool down)
{
    if (!m_process || !event || m_inputSuspended)
        return;

    const MouseButton button = mouseButtonFromQt(event->button());
    if (button == MouseButton::None)
        return;

    m_mouseState.notePointerPosition(pointFromMouseEvent(event));
    syncMouseModifiers(mouseFlagsFromEvent(event));
    m_process->sendMouseButton(button, down, m_mouseState.currentPointerPosition(), reportedViewSize());

    m_mouseState.noteButton(button, down);

    if (m_mouseState.pressedButtons() != 0)
        grabMouse();
    else
        releaseMouse();
}

bool QtRdpSessionWidget::shouldForwardMouseMove() const
{
    // Hover only drives the remote pointer for the session that owns the input
    // (see sessionOwnsWindowFocus) - the same rule the remote cursor follows,
    // so what the user sees and what the session receives cannot disagree.
    return sessionOwnsWindowFocus();
}

bool QtRdpSessionWidget::canCaptureSystemKeys() const
{
    return m_process && m_state == FreeRdpProcess::State::Running && isVisible() && hasFocus();
}

bool QtRdpSessionWidget::hasWindowFocus() const
{
    return hasFocus();
}

void QtRdpSessionWidget::releaseKeyboardInputForTargetTransfer()
{
    releaseAllPressedKeys();
}

bool QtRdpSessionWidget::shouldCaptureLowLevelKey(const RdpLowLevelKeyEvent &event,
                                                  const RdpKeyboardPhysicalState &physical) const
{
    return m_keyboardRouter.shouldCaptureLowLevelKey(event, physical);
}

std::uint32_t QtRdpSessionWidget::messageForLowLevelKey(const RdpLowLevelKeyEvent &event,
                                                        const RdpKeyboardPhysicalState &physical) const
{
    return m_keyboardRouter.messageForLowLevelKey(event, physical);
}

void QtRdpSessionWidget::forwardNativeKeyMessage(std::uint32_t message,
                                                 std::uintptr_t wParam,
                                                 std::intptr_t lParam)
{
    if (!m_process)
        return;

    const unsigned int virtualKey = static_cast<unsigned int>(wParam);
    const auto nativeEvent = keyEventInfoFromMessage(message, wParam, lParam);
    if (!nativeEvent)
        return;

    sendKeyboardActions(m_keyboardRouter.handleKeyMessage(message,
                                                          virtualKey,
                                                          *nativeEvent,
                                                          rdp::physical_keyboard::physicalKeyboardState()));
}

void QtRdpSessionWidget::sendKeyEvent(QKeyEvent *event, bool down)
{
    if (!m_process || !event || m_inputSuspended)
        return;

    // A disconnected pane does not own the keyboard: without a live session
    // the key is not accepted here and bubbles to the main window (Alt+F4,
    // shortcuts) - matching the MFC pane's NotHandled path.
    if (m_state != FreeRdpProcess::State::Running) {
        event->ignore();
        return;
    }

    if (!rdpbox::shouldForwardQtKeyEvent(*event, down)) {
        event->accept();
        return;
    }

#ifndef _WIN32
    // X11/Wayland deliver evdev scan codes (X keycode = evdev + 8); evdev
    // numbers equal XT set-1 codes on the main block and need a small table
    // for the E0-prefixed extension keys.
    const int evdev = event->nativeScanCode() - 8;
    static const struct
    {
        int evdev;
        std::uint16_t xt;
    } kExtendedKeys[] = {
        {97, 0x1D},   // right ctrl
        {100, 0x38},  // right alt
        {102, 0x52},  // insert
        {103, 0x48},  // up
        {104, 0x47},  // home
        {105, 0x4B},  // left
        {106, 0x4D},  // right
        {107, 0x4F},  // end
        {108, 0x50},  // down
        {110, 0x49},  // prior
        {111, 0x51},  // next
        {119, 0x53},  // delete
        {98, 0x35},   // kp divide
        {99, 0x46},   // sysrq
        {125, 0x5B},  // left win
        {126, 0x5C},  // right win
        {127, 0x5D},  // menu
    };
    KeyIdentifier key;
    key.extended = false;
    bool identified = false;
    for (const auto &entry : kExtendedKeys) {
        if (evdev == entry.evdev) {
            key.scanCode = entry.xt;
            key.extended = true;
            identified = true;
            break;
        }
    }
    if (!identified) {
        if (evdev < 1 || evdev > 0x58) {
            event->ignore();
            return;
        }
        key.scanCode = static_cast<std::uint16_t>(evdev);
        identified = true;
    }

    RdpKeyboardInputRouter::KeyAction action;
    action.key = key;
    action.down = down;
    action.wasDown = event->isAutoRepeat();
    sendKeyboardActions({action});
    event->accept();
#else
    const unsigned int virtualKey = static_cast<unsigned int>(event->nativeVirtualKey());
    const auto key = rdpbox::keyIdentifierFromQtEvent(*event);
    if (!key) {
        event->ignore();
        return;
    }

    const std::uint32_t message = keyMessageFromQtEvent(event, down);
    const std::intptr_t lParam = makeKeyLParam(*key, down, event->isAutoRepeat());
    const auto nativeEvent = keyEventInfoFromMessage(message, virtualKey, lParam);
    if (!nativeEvent) {
        event->ignore();
        return;
    }

    sendKeyboardActions(m_keyboardRouter.handleKeyMessage(message,
                                                          virtualKey,
                                                          *nativeEvent,
                                                          rdp::physical_keyboard::physicalKeyboardState()));
    event->accept();
#endif // _WIN32
}

void QtRdpSessionWidget::sendKeyboardAction(const RdpKeyboardInputRouter::KeyAction &action)
{
    if (!m_process)
        return;

    m_process->sendKey(action.key, action.down, action.wasDown);
}

void QtRdpSessionWidget::sendKeyboardActions(
    const std::vector<RdpKeyboardInputRouter::KeyAction> &actions)
{
    for (const auto &action : actions)
        sendKeyboardAction(action);
}

void QtRdpSessionWidget::releasePressedMouseButtons()
{
    const unsigned int pressedButtons = m_mouseState.pressedButtons();
    m_mouseState.clearPressedButtons();
    releaseMouse();

    if (pressedButtons == 0)
        return;

    if (!m_process || m_process->state() != FreeRdpProcess::State::Running)
        return;

    // The release is what ends the remote drag, so it still goes out now that
    // this pane no longer owns the input.
    const PointI point = m_mouseState.currentPointerPosition();
    const SizeI size = reportedViewSize();
    if ((pressedButtons & (1u << 0)) != 0)
        m_process->sendMouseButton(MouseButton::Left, false, point, size);
    if ((pressedButtons & (1u << 1)) != 0)
        m_process->sendMouseButton(MouseButton::Right, false, point, size);
    if ((pressedButtons & (1u << 2)) != 0)
        m_process->sendMouseButton(MouseButton::Middle, false, point, size);
    if ((pressedButtons & (1u << 3)) != 0)
        m_process->sendMouseButton(MouseButton::Back, false, point, size);
    if ((pressedButtons & (1u << 4)) != 0)
        m_process->sendMouseButton(MouseButton::Forward, false, point, size);
}

void QtRdpSessionWidget::releaseAllPressedKeys()
{
    if (!m_process || m_process->state() != FreeRdpProcess::State::Running) {
        m_keyboardRouter.reset();
        return;
    }

    sendKeyboardActions(m_keyboardRouter.releaseAllPressedKeys());
}
