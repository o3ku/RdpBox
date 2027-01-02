#include <afxwin.h>
#include <cassert>
#include <algorithm>
#include <cstring>
#ifdef _MSC_VER
#include <crtdbg.h>
#endif

#include "mfcui/session/RdpSessionView.h"
#include "common/rdp/RdpCursorClassifier.h"
#include <freerdp/gdi/gdi.h>
#include "common/rdp/FreeRdpProcessNative.h"

#include <cstdio>
#include <cstdlib>

#undef assert
#define assert(condition) do { if (!(condition)) { std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", #condition, __FILE__, __LINE__); std::exit(EXIT_FAILURE); } } while (false)
struct RdpCursorLifecycleTestAccess
{
    static void run(const char *scenario)
    {
        CWnd parent;
        const CString className = AfxRegisterWndClass(0, LoadCursor(nullptr, IDC_ARROW));
        assert(parent.CreateEx(0, className, L"Cursor lifecycle test", WS_OVERLAPPEDWINDOW,
                               0, 0, 300, 200, nullptr, 0));
        CRdpSessionView view;
        assert(view.create(&parent, CRect(0, 0, 250, 150)));
        POINT position{};
        assert(::GetCursorPos(&position));
        parent.SetWindowPos(nullptr, position.x - 80, position.y - 80, 0, 0,
                            SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        parent.ShowWindow(SW_SHOWNOACTIVATE);
        view.m_process = std::make_shared<FreeRdpProcess>();
        view.m_process->updateStateFromBackend(FreeRdpProcess::State::Running);
        HCURSOR previous = ::GetCursor();

        if (std::strcmp(scenario, "frames") == 0) {
            std::vector<BYTE> pixels(16 * 16 * 4, 0xFF);
            rdpGdi gdi{};
            gdi.width = gdi.height = 16;
            gdi.stride = 64;
            gdi.primary_buffer = pixels.data();
            rdpContext context{};
            context.gdi = &gdi;
            view.m_process->writeFrameFromContext(&context);
            view.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            assert(view.m_cachedFrame.width == 16);
            int frameWakes = 0;
            view.m_process->setFrameUpdatedCallback([&] { ++frameWakes; });
            view.ShowWindow(SW_HIDE);
            std::fill(pixels.begin(), pixels.end(), 0x55);
            view.m_process->writeFrameFromContext(&context);
            // A hidden live tab pins no displayed frame (issue #34 item 8).
            assert(frameWakes == 0 && view.m_cachedFrame.empty()
                   && view.m_cachedFrame.pixels.capacity() == 0);
            view.ShowWindow(SW_SHOWNOACTIVATE);
            // A tiny first delta after showing must also restore the rest of the primary.
            const RECT dirty = {0, 0, 1, 1};
            view.m_process->writeFrameFromContext(&context, &dirty, 1);
            view.m_process->writeFrameFromContext(&context, nullptr, 0, true);
            assert(frameWakes == 1); // the late restore lost the race to a real paint
            view.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            assert(view.m_cachedFrame.pixels.back() == 0x55);

            view.MoveWindow(0, 0, 16, 16);
            parent.UpdateWindow();
            view.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            // Mark the gap between the two regions: a full repaint would overwrite it.
            const COLORREF marker = RGB(33, 66, 99);
            assert(CClientDC(&view).SetPixel(8, 8, marker) == marker);
            const RECT first = {2, 3, 4, 5};
            const RECT late = {12, 10, 14, 11};
            std::fill(pixels.begin(), pixels.end(), 0xCC);
            view.m_process->writeFrameFromContext(&context, &first, 1);
            view.OnRdpFrameUpdated(0, view.m_processGeneration);
            // The wake must leave a real update region. RDW_INTERNALPAINT leaves none,
            // and under CWinApp::Run that paint never comes: the view freezes while
            // frames keep arriving (issue #25).
            {
                RECT update = {};
                assert(::GetUpdateRect(view.GetSafeHwnd(), &update, FALSE) && "no update region after frame wake");
                assert(update.right > update.left && update.bottom > update.top);
            }
            // The second delta arrived after the wake but before BeginPaint.
            view.m_process->writeFrameFromContext(&context, &late, 1);
            MSG paint = {};
            for (int i = 0; i < 10 && ::PeekMessageW(&paint, nullptr, WM_PAINT, WM_PAINT, PM_REMOVE); ++i) {
                ::DispatchMessageW(&paint);
                if (paint.hwnd == view.GetSafeHwnd())
                    break;
            }
            assert(paint.hwnd == view.GetSafeHwnd());
            assert(view.m_cachedFrameGeneration == 5);
            {
                CClientDC dc(&view);
                assert(dc.GetPixel(2, 3) == RGB(204, 204, 204));
                assert(dc.GetPixel(13, 10) == RGB(204, 204, 204));
                assert(dc.GetPixel(8, 8) == marker);
            }
            view.MoveWindow(0, 0, 250, 150);
            const auto displayed = view.m_cachedFrame.pixels;
            const auto* storage = view.m_cachedFrame.pixels.data();
            std::fill(pixels.begin(), pixels.end(), 0);
            view.m_process->writeFrameFromContext(&context);
            view.m_process->updateStateFromBackend(FreeRdpProcess::State::Finished);
            view.onStateChanged(FreeRdpProcess::State::Finished);
            view.m_process->writeFrameFromContext(&context);
            view.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            assert(view.m_cachedFrame.pixels == displayed);
            assert(view.m_cachedFrame.pixels.data() == storage);
            view.stopProcess(true);
            assert(!view.m_process && view.m_cachedFrame.pixels == displayed);
            // The disconnected pane's backdrop survives tab switches.
            view.ShowWindow(SW_HIDE);
            assert(view.m_cachedFrame.pixels == displayed);
            view.ShowWindow(SW_SHOWNOACTIVATE);
            assert(view.m_cachedFrame.pixels == displayed);
            view.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            HDC dc = ::GetDC(view.GetSafeHwnd());
            assert(dc);
            const COLORREF corner = ::GetPixel(dc, 0, 0);
            ::ReleaseDC(view.GetSafeHwnd(), dc);
            assert(corner != CLR_INVALID && corner != RGB(17, 17, 17));
            assert(!view.m_overlayText.IsEmpty());
            view.stopProcess(false);
            assert(view.m_cachedFrame.empty() && view.m_cachedFrame.pixels.capacity() == 0);
            view.DestroyWindow();
            parent.DestroyWindow();
            return;
        }
        if (std::strcmp(scenario, "empty") == 0) {
            assert(!view.m_cursorHandle);
            view.SendMessage(WM_SETCURSOR, reinterpret_cast<WPARAM>(view.GetSafeHwnd()),
                             MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
            assert(::GetCursor() == LoadCursor(nullptr, IDC_ARROW));
        } else {
            FrameBuffer frame;
            frame.width = frame.height = 16;
            frame.stride = 64;
            frame.pixels.assign(16 * 64, 0xFF);
            CursorInfo custom = RdpCursorClassifier::createCursor(frame, {0, 0});
            assert(custom.handle);
            view.m_process->updateCursorFromBackend(custom);
            destroyCursorInfo(custom);
            view.updateCursorFromProcess();
            const HCURSOR expected = view.m_cursorHandle;
            assert(expected);
            view.m_remoteCursor.noteReleased();
            ::SetCursor(LoadCursor(nullptr, IDC_IBEAM));
            if (std::strcmp(scenario, "paint") == 0)
                view.RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            else
                view.applyRemoteCursor();
            assert(::GetCursor() == expected);
            view.releaseCursorHandle();
            view.m_remoteCursor.noteReleased();
            view.SendMessage(WM_SETCURSOR, reinterpret_cast<WPARAM>(view.GetSafeHwnd()),
                             MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
            assert(::GetCursor() == LoadCursor(nullptr, IDC_ARROW));
            assert(view.m_remoteCursor.needsApply());
        }
        // Hidden is intentional only when explicitly requested by the session.
        view.m_process->updateCursorFromBackend({CursorKind::Hidden, nullptr, false});
        view.updateCursorFromProcess();
        view.SendMessage(WM_SETCURSOR, reinterpret_cast<WPARAM>(view.GetSafeHwnd()),
                         MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
        assert(::GetCursor() == nullptr);
        ::SetCursor(previous);
        view.DestroyWindow();
        parent.DestroyWindow();
    }
};

int main(int argc, char **argv)
{
#ifdef _MSC_VER
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif
    CWinApp app;
    assert(AfxWinInit(GetModuleHandle(nullptr), nullptr, GetCommandLine(), 0));
    RdpCursorLifecycleTestAccess::run(argc > 1 ? argv[1] : "empty");
    return 0;
}
