#include <QApplication>
#include <QCursor>
#include <QEvent>
#include <QPaintEvent>
#include <cassert>
#include <algorithm>
#include <cstdio>
#include <cstring>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

#include "qtui/QtRdpSessionWidget.h"
#include <freerdp/freerdp.h>
#include <freerdp/gdi/gdi.h>
#include <QColor>
#include <QImage>

#include <cstdlib>

#undef assert
#define assert(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", #condition, __FILE__, __LINE__); std::exit(EXIT_FAILURE); } } while (false)
struct RdpCursorLifecycleTestAccess
{
    static void runCandidateFallback(rdpContext &context, bool secondConnects)
    {
        using State = FreeRdpProcess::State;
        Profile profile;
        profile.name = L"fallback";
        profile.host = L"127.0.0.1";
        profile.port = 1;
        profile.extraAddresses = {L"127.0.0.1:2"};
        std::vector<State> notifications;
        QtRdpSessionWidget widget(profile);
        widget.setStateChangedCallback([&](State state) {
            assert(widget.state() == state);
            notifications.push_back(state);
        });

        // Exercise the actual transitions, stopping just before the network starts.
        widget.m_sequence.reset(profile);
        const auto *first = widget.prepareCandidate();
        assert(first && first->port == 1);
        const auto oldProcess = widget.m_process;
        const auto oldWake = widget.m_frameWakeup;
        oldProcess->writeFrameFromContext(&context);
        widget.consumeFrame();
        assert(!widget.m_frame.empty() && widget.m_frameGeneration != 0);

        // Leave the old frame wake and a duplicate Finished queued across the switch.
        oldProcess->updateStateFromBackend(State::Finished);
        const auto *second = widget.updateState(State::Finished);
        assert(second && second->port == 2);
        assert(widget.m_process != oldProcess && oldProcess->desktopSize().width == 0);
        assert(widget.m_frameWakeup != oldWake && !oldWake->isOpen());
        QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        assert(widget.m_frameWakeup->isOpen() && widget.m_connectSequenceActive);
        assert(widget.state() == State::Starting);
        assert((notifications == std::vector<State>{State::Starting, State::Starting}));
        assert(widget.m_frame.empty() && widget.m_frameGeneration == 0);
        assert(widget.m_frameGate.active && widget.m_frameGate.waitingForFirstContentFrame);
        assert(!widget.m_frameGate.resolutionUpdatePending && widget.m_frameGate.remaining == 0);

        if (secondConnects) {
            widget.m_process->updateStateFromBackend(State::Running);
            QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
            assert(widget.isConnected() && !widget.m_connectSequenceActive);
            assert(notifications.back() == State::Running);
            const int frames = rdp::session_view::initialFrameDiscardCount(false);
            assert(widget.m_frameGate.remaining == frames);
            for (int i = 1; i <= frames; ++i) {
                widget.m_process->writeFrameFromContext(&context);
                QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
                assert(widget.m_frame.empty() == (i < frames));
            }
        }

        widget.m_process->updateStateFromBackend(State::Finished);
        QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        assert(widget.state() == State::Finished && !widget.m_connectSequenceActive);
        assert(!widget.m_frameWakeup->isOpen() && !widget.m_frameGate.active);
        assert(std::count(notifications.begin(), notifications.end(), State::Finished) == 1);
        if (secondConnects)
            assert(!widget.m_frame.empty() && !widget.m_sequence.exhausted());
        else
            assert(widget.m_sequence.exhausted()
                   && widget.m_overlayText == QString::fromStdWString(widget.m_sequence.overlayText()));
    }

    static void runFrames()
    {
        std::vector<BYTE> pixels(80 * 60 * 4, 0xFF);
        rdpGdi gdi{};
        gdi.width = 80;
        gdi.height = 60;
        gdi.stride = 80 * 4;
        gdi.primary_buffer = pixels.data();
        rdpContext context{};
        context.gdi = &gdi;
        {
            QtRdpSessionWidget foreground(Profile{});
            foreground.show();
            QApplication::setActiveWindow(&foreground);
            foreground.setFocus();
            QApplication::processEvents();
            assert(foreground.hasFocus() && rdp::session_view_input::isKeyboardTarget(&foreground));
            runCandidateFallback(context, false);
            runCandidateFallback(context, true);
            assert(foreground.hasFocus() && rdp::session_view_input::isKeyboardTarget(&foreground));
        }

        QtRdpSessionWidget widget(Profile{});
        widget.resize(80, 60);
        widget.m_process->updateStateFromBackend(FreeRdpProcess::State::Running);
        widget.updateState(FreeRdpProcess::State::Running);
        widget.m_frameGate = {};
        widget.m_process->writeFrameFromContext(&context);
        QApplication::processEvents();
        assert(widget.m_frame.width == 80 && widget.m_frame.height == 60);
        for (int i = 0; i < 1000; ++i) {
            std::fill(pixels.begin(), pixels.end(), i == 999 ? 0xFF : 0);
            widget.m_process->writeFrameFromContext(&context);
        }
        assert(!widget.m_frameWakeup->request());
        QApplication::processEvents();
        assert(widget.m_frame.pixels.front() == 0xFF);
        widget.show();
        QApplication::processEvents();
        const auto beforeHide = widget.m_frameGeneration;
        widget.hide();
        std::fill(pixels.begin(), pixels.end(), 0x44);
        for (int i = 0; i < 1000; ++i)
            widget.m_process->writeFrameFromContext(&context);
        assert(widget.m_frameWakeup->request()); // no frame wake queued while hidden
        assert(widget.m_frameWakeup->beginProcessing());
        widget.consumeFrame();
        // A hidden live tab pins no displayed frame (issue #34 item 8);
        // only the GDI primary in this fixture still holds the pixels.
        assert(widget.m_frameGeneration == beforeHide && widget.m_frame.empty()
               && widget.m_frame.pixels.capacity() == 0);
        widget.show();
        // No network worker in this fixture: replay the local primary as the worker would.
        widget.m_process->writeFrameFromContext(&context, nullptr, 0, true);
        QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        assert(widget.m_frameGeneration == beforeHide + 1000 && widget.m_frame.pixels.front() == 0x44);
        // Static desktop: hide and return with no paint in between. The
        // restore snapshot of the already-presented generation must still
        // be consumed, not discarded as already seen.
        widget.hide();
        assert(widget.m_frame.empty() && widget.m_frame.pixels.capacity() == 0);
        widget.show();
        widget.m_process->writeFrameFromContext(&context, nullptr, 0, true);
        QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        assert(widget.m_frameGeneration == beforeHide + 1001 && widget.m_frame.pixels.front() == 0x44);
        std::fill(pixels.begin(), pixels.end(), 0xFF);
        widget.m_process->writeFrameFromContext(&context);
        QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        assert(widget.m_frame.pixels.front() == 0xFF);

        struct PaintTracker : QObject
        {
            QRegion painted;
            bool eventFilter(QObject *, QEvent *event) override
            {
                if (event->type() == QEvent::Paint)
                    painted += static_cast<QPaintEvent *>(event)->region();
                return false;
            }
        } tracker;
        QApplication::processEvents();
        // Flush any pending full-widget update (show/restore) before
        // tracking, or it coalesces into the damage paints below and the
        // region legitimately contains the center.
        QApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
        widget.installEventFilter(&tracker);
        const RECT left = {1, 2, 4, 5};
        const RECT right = {70, 52, 75, 59};
        widget.m_process->writeFrameFromContext(&context, &left, 1);
        widget.m_process->writeFrameFromContext(&context, &right, 1);
        QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        QApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
        // Windows may enforce a minimum width on the top-level fixture.
        assert(tracker.painted.contains(QPoint(widget.width() * 2 / 80, widget.height() * 3 / 60)));
        assert(tracker.painted.contains(QPoint(widget.width() * 72 / 80, widget.height() * 55 / 60)));
        assert(!tracker.painted.contains(widget.rect().center()));
        tracker.painted = {};
        widget.m_overlayText = QStringLiteral("Connecting...");
        widget.m_frameGate = {true, 1, true, false};
        widget.m_process->writeFrameFromContext(&context, &left, 1);
        QApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        QApplication::sendPostedEvents(nullptr, QEvent::UpdateRequest);
        assert(widget.m_overlayText.isEmpty() && tracker.painted.contains(widget.rect().center()));
        widget.removeEventFilter(&tracker);

        const auto shown = widget.m_frame.pixels;
        const auto* storage = widget.m_frame.pixels.data();
        std::fill(pixels.begin(), pixels.end(), 0);
        widget.m_process->writeFrameFromContext(&context);
        // Finished retires the undelivered frame and invalidates its queued wake.
        widget.m_process->updateStateFromBackend(FreeRdpProcess::State::Finished);
        widget.updateState(FreeRdpProcess::State::Finished);
        widget.m_process->writeFrameFromContext(&context);
        widget.consumeFrame();
        QApplication::processEvents();
        assert(widget.m_frame.pixels == shown && widget.m_frame.pixels.data() == storage);
        assert(!widget.m_overlayText.isEmpty());
        assert(!widget.m_frameWakeup->request());
        QImage rendered(widget.size(), QImage::Format_ARGB32);
        widget.render(&rendered);
        assert(rendered.pixelColor(0, 0) == QColor(Qt::white));
        widget.stopProcess(true);
        assert(widget.m_frame.pixels == shown);
        // The disconnected pane's backdrop survives tab switches.
        widget.hide();
        assert(widget.m_frame.pixels == shown);
        widget.show();
        QApplication::processEvents();
        assert(widget.m_frame.pixels == shown);
        // A fresh binding does not revive an old queued wake or frozen process.
        const auto oldWake = widget.m_frameWakeup;
        widget.m_process = std::make_shared<FreeRdpProcess>();
        widget.bindProcessCallbacks();
        widget.m_frameGeneration = 0;
        widget.m_process->updateStateFromBackend(FreeRdpProcess::State::Running);
        widget.updateState(FreeRdpProcess::State::Running);
        widget.m_process->writeFrameFromContext(&context);
        widget.consumeFrame();
        assert(widget.m_frame.pixels != shown);
        // Queued callbacks from a prior binding of the SAME process are ignored.
        widget.m_process->updateStateFromBackend(FreeRdpProcess::State::Finished);
        const auto staleWake = widget.m_frameWakeup;
        widget.bindProcessCallbacks();
        widget.updateState(FreeRdpProcess::State::Starting);
        QApplication::processEvents();
        assert(widget.m_state == FreeRdpProcess::State::Starting);
        assert(!staleWake->isOpen() && widget.m_frameWakeup->isOpen());
        assert(!oldWake->beginProcessing());
    }
    static void run(const char *scenario)
    {
        QtRdpSessionWidget widget(Profile{});
        widget.m_process = std::make_shared<FreeRdpProcess>();
        widget.m_process->updateStateFromBackend(FreeRdpProcess::State::Running);
        widget.updateState(FreeRdpProcess::State::Running);
        widget.resize(300, 200);
        widget.show();
        QApplication::setActiveWindow(&widget);
        widget.setFocus();
        QApplication::processEvents();
        assert(widget.hasFocus());
        widget.m_process->updateCursorFromBackend({CursorKind::Hidden, nullptr, false});
        widget.updateCursor();
        assert(widget.cursor().shape() == Qt::BlankCursor);

        if (std::strcmp(scenario, "stop") == 0) {
            widget.stopProcess();
        } else {
            widget.m_process->updateStateFromBackend(FreeRdpProcess::State::Finished);
            widget.updateState(FreeRdpProcess::State::Finished);
            if (std::strcmp(scenario, "late") == 0)
                widget.updateCursor(); // a cursor callback queued before disconnect
        }
        assert(widget.cursor().shape() == Qt::ArrowCursor);
        assert(!widget.m_remoteCursor.hasCursor());
        // A new running session can still explicitly request a hidden cursor.
        widget.m_process->updateStateFromBackend(FreeRdpProcess::State::Running);
        widget.updateState(FreeRdpProcess::State::Running);
        widget.m_process->updateCursorFromBackend({CursorKind::Hidden, nullptr, false});
        widget.updateCursor();
        assert(widget.cursor().shape() == Qt::BlankCursor);
        widget.m_process->resetCursorFromBackend();
        widget.updateCursor();
        assert(widget.cursor().shape() == Qt::ArrowCursor);
        widget.close();
    }
};

int main(int argc, char **argv)
{
#ifdef _MSC_VER
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    QApplication app(argc, argv);
    if (argc > 1 && std::strcmp(argv[1], "frames") == 0)
        RdpCursorLifecycleTestAccess::runFrames();
    else
        RdpCursorLifecycleTestAccess::run(argc > 1 ? argv[1] : "finished");
    return 0;
}
