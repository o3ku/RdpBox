#include "RdpBoxApp.h"

#include "common/AppPaths.h"
#include "common/rdp/FreeRdpProcess.h"
#include "common/rdp/RdpSessionKeyboardHook.h"
#include "common/PasswordProtectionStartup.h"
#include "MainWindow.h"
#include "mfcui/FlatMessageDialog.h"

#include <objbase.h>
#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "ws2_32.lib")

BEGIN_MESSAGE_MAP(CRdpBoxApp, CWinApp)
END_MESSAGE_MAP()

CRdpBoxApp theApp;

void CRdpBoxApp::setStartupConnectionNames(std::vector<std::wstring> connectionNames,
                                           std::vector<std::wstring> consoleConnectionNames)
{
    m_startupConnectionNames = std::move(connectionNames);
    m_startupConsoleConnectionNames = std::move(consoleConnectionNames);
}

const std::vector<std::wstring> &CRdpBoxApp::startupConnectionNames() const
{
    return m_startupConnectionNames;
}

bool CRdpBoxApp::ensurePasswordProtectionReady()
{
    // WinMain applied --portable before InitInstance, so the flag is already
    // persisted (or already failed) and initialize() follows it.
    return PasswordProtectionStartup::initialize();
}

BOOL CRdpBoxApp::InitInstance()
{
    INITCOMMONCONTROLSEX commonControls = {};
    commonControls.dwSize = sizeof(commonControls);
    commonControls.dwICC = ICC_WIN95_CLASSES | ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&commonControls);

    const HRESULT initResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(initResult))
        return FALSE;

    m_comInitialized = true;

    WSADATA wsaData = {};
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        cleanupSubsystems();
        return FALSE;
    }
    m_wsaInitialized = true;

    if (!CWinApp::InitInstance()) {
        cleanupSubsystems();
        return FALSE;
    }

    // GetProfileInt/WriteProfileInt only persist after SetRegistryKey;
    // without it, reads return defaults and writes silently go nowhere.
    SetRegistryKey(L"RdpBox");

    // A false return is not fatal: ProfileRepository warns about dropped
    // passwords on save, which beats exiting without a message.
    ensurePasswordProtectionReady();

    auto *frame = new MainWindow();
    if (!frame->createShell()) {
        delete frame;
        cleanupSubsystems();
        return FALSE;
    }
    frame->setStartupConnectionNames(m_startupConnectionNames, m_startupConsoleConnectionNames);

    m_pMainWnd = frame;
    frame->ShowWindow(SW_SHOW);
    frame->UpdateWindow();

    // After the window exists, so the message box has an owner. Only accurate
    // now: the flag really could not be persisted, so settings and profiles
    // fall back to APPDATA with the DPAPI password mode.
    if (AppPaths::portableModeEnableFailed()) {
        const std::wstring executableDirectory = AppPaths::executableDirectory();
        CString message;
        message.Format(L"Portable mode is unavailable: %s is not writable. "
                       L"Settings and profiles fall back to your user profile directory.",
                       executableDirectory.c_str());
        flatMessageBox(frame, message, L"Portable mode", MB_OK | MB_ICONWARNING);
    }
    frame->PostMessage(m_startupConnectionNames.empty() && m_startupConsoleConnectionNames.empty()
                           ? MainWindow::WM_APP_OPEN_CONNECTIONS
                           : MainWindow::WM_APP_OPEN_STARTUP_CONNECTIONS,
                       FALSE,
                       0);
    return TRUE;
}

int CRdpBoxApp::ExitInstance()
{
    cleanupSubsystems();
    return CWinApp::ExitInstance();
}

void CRdpBoxApp::cleanupSubsystems()
{
    if (m_wsaInitialized) {
        rdp::session_view_input::suspendKeyboardHookForBlockingCall();
        FreeRdpProcess::waitForPendingCloses();
        WSACleanup();
        m_wsaInitialized = false;
    }
    if (m_comInitialized) {
        CoUninitialize();
        m_comInitialized = false;
    }
}
