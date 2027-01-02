#include "RdpBoxApp.h"
#include "common/AppPaths.h"
#include "common/ConnectionLaunchArgs.h"
#include "common/SingleInstance.h"

#include <afxwin.h>
#include <shellapi.h>

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

extern "C" int WINAPI WinMain(HINSTANCE hInstance,
                               HINSTANCE hPrevInstance,
                               LPSTR,
                               int nCmdShow)
{
    // Parse first, act later: --portable must not be applied by a second
    // launch that only forwards to the running instance (it would flip the
    // portable flag under that instance).
    launch::LaunchArguments startup;
    int argc = 0;
    LPWSTR *argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv) {
        std::vector<std::wstring> arguments;
        for (int i = 1; i < argc; ++i) {
            if (argv[i])
                arguments.emplace_back(argv[i]);
        }
        startup = launch::parseLaunchArguments(arguments);
        ::LocalFree(argv);
    }

    HANDLE mutex = ::CreateMutexW(nullptr, TRUE,
                                  single_instance::mutexName(single_instance::FrontEnd::Mfc));
    if (mutex && ::GetLastError() == ERROR_ALREADY_EXISTS) {
        ::CloseHandle(mutex);
        HWND existing = single_instance::waitForExistingMainWindow(
            single_instance::FrontEnd::Mfc, 5000);
        if (existing) {
            single_instance::forwardLaunchArguments(existing, startup);
            single_instance::bringToForeground(existing);
        }
        return 0;
    }

    if (startup.portable)
        AppPaths::enablePortableMode();
    theApp.setStartupConnectionNames(std::move(startup.connectionNames),
                                     std::move(startup.consoleConnectionNames));

    if (!AfxWinInit(hInstance, hPrevInstance, GetCommandLineW(), nCmdShow))
        return FALSE;

    CWinThread *thread = AfxGetThread();
    if (!thread)
        return FALSE;

    if (!thread->InitInstance()) {
        const int exitCode = thread->ExitInstance();
        AfxWinTerm();
        return exitCode;
    }

    const int exitCode = thread->Run();
    AfxWinTerm();
    return exitCode;
}
