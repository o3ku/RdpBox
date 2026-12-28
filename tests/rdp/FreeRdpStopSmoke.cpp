// Acceptance test for the stop()/worker hand-over: a connection that fails
// fast, followed by the destructor calling stop(), must not touch the freerdp
// context after the worker released it.
//
// _CRTDBG_DELAY_FREE_MEM_DF keeps freed blocks around (filled with 0xDD)
// instead of handing them back to the allocator, so a stale dereference
// crashes here instead of silently reading recycled memory.

#undef NDEBUG
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>

#include <crtdbg.h>

#include "common/rdp/FreeRdpProcess.h"
#include "common/rdp/RdpWorkerWakeup.h"

int main()
{
    _CrtSetDbgFlag(_CrtSetDbgFlag(_CRTDBG_REPORT_FLAG)
                   | _CRTDBG_ALLOC_MEM_DF | _CRTDBG_DELAY_FREE_MEM_DF);

    {
        using Result = RdpWorkerWakeup::Result;
        RdpWorkerWakeup wake;
        HANDLE handles[MAXIMUM_WAIT_OBJECTS] = {};
        handles[0] = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        assert(handles[0]);
        for (int i = 0; i < 100; ++i) {
            wake.signal();
            assert(wake.wait(handles, 1, false) == Result::Local);
            wake.reset();
            assert(WaitForSingleObject(handles[1], 0) == WAIT_TIMEOUT);
        }
        assert(wake.wait(handles, 1, true) == Result::Timeout);
        assert(SetEvent(handles[0]));
        wake.signal();
        assert(wake.wait(handles, 1, false) == Result::Network);
        assert(ResetEvent(handles[0]));
        assert(wake.wait(handles, 1, false) == Result::Local);
        for (DWORD i = 1; i < MAXIMUM_WAIT_OBJECTS; ++i) {
            handles[i] = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            assert(handles[i]);
        }
        assert(wake.wait(handles, MAXIMUM_WAIT_OBJECTS, false) == Result::Timeout);
        for (HANDLE handle : handles)
            CloseHandle(handle);
    }

    for (int round = 0; round < 3; ++round) {
        FreeRdpProcess process;
        // The callback runs on the worker thread.
        std::atomic_bool finished{false};
        process.setStateChangedCallback([&finished](FreeRdpProcess::State state) {
            if (state == FreeRdpProcess::State::Finished)
                finished.store(true);
        });
        // Port 1 on loopback refuses immediately: the worker reports Finished
        // before stop() ever runs, which is the window this test is about.
        process.start(L"127.0.0.1", 1, {}, {}, 1280, 720);
        for (int waited = 0; !finished.load() && waited < 30000; waited += 50)
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        assert(finished.load());
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }

    // A retired tab must ignore late notifications even while the process lives on.
    {
        auto process = std::make_shared<FreeRdpProcess>();
        int notifications = 0;
        process->setStateChangedCallback([&](FreeRdpProcess::State) { ++notifications; });
        process->updateStateFromBackend(FreeRdpProcess::State::Running);
        FreeRdpProcess::closeAsync(process);
        process->updateStateFromBackend(FreeRdpProcess::State::Finished);
        assert(notifications == 1);
    }

    std::weak_ptr<FreeRdpProcess> retired[3];
    for (auto &weak : retired) {
        auto process = std::make_shared<FreeRdpProcess>();
        weak = process;
        process->start(L"127.0.0.1", 1, {}, {}, 1280, 720);
        FreeRdpProcess::closeAsync(std::move(process));
    }
    FreeRdpProcess::waitForPendingCloses();
    for (const auto &weak : retired)
        assert(weak.expired());

    std::puts("FreeRdpStopSmoke passed");
    return 0;
}
