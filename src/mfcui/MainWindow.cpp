#include "MainWindow.h"
#include "mfcui/FlatMessageDialog.h"

#include "common/Win32String.h"
#include "common/profiles/ProfileRepository.h"
#include "mfcui/session/RdpSessionView.h"
#include "mfcui/session/SessionManager.h"
#include "mfcui/AboutDialog.h"
#include "common/ui/MainWindowActivation.h"
#include "common/AppPaths.h"
#include "common/SingleInstance.h"
#include "common/ui/MainWindowSessionBehavior.h"
#include "common/ui/MainWindowShortcuts.h"
#include "mfcui/ShortcutsDialog.h"
#include "mfcui/Win10Theme.h"
#include "resources/resource.h"

#include <cstdio>

IMPLEMENT_DYNAMIC(MainWindow, CFrameWnd)

BEGIN_MESSAGE_MAP(MainWindow, CFrameWnd)
    ON_WM_CREATE()
    ON_WM_SIZE()
    ON_WM_CLOSE()
    ON_WM_COPYDATA()
    ON_WM_DESTROY()
    ON_WM_ACTIVATE()
    ON_WM_ERASEBKGND()
    ON_WM_NCACTIVATE()
    ON_WM_PAINT()
    ON_WM_TIMER()
    ON_WM_LBUTTONDOWN()
    ON_WM_LBUTTONDBLCLK()
    ON_WM_MOUSEMOVE()
    ON_WM_MOUSELEAVE()
    ON_WM_CONTEXTMENU()
    ON_COMMAND(ID_MAIN_NEW, &MainWindow::OnMainNew)
    ON_COMMAND(ID_MAIN_CONNECTIONS, &MainWindow::OnOpenConnections)
    ON_COMMAND(ID_MAIN_SHORTCUTS, &MainWindow::OnMainShortcuts)
    ON_COMMAND(ID_MAIN_ABOUT, &MainWindow::OnMainAbout)
    ON_COMMAND(ID_MAIN_CHECK_UPDATE, &MainWindow::OnMainCheckUpdate)
    ON_MESSAGE(WM_NCCALCSIZE, &MainWindow::OnNcCalcSize)
    ON_MESSAGE(WM_NCLBUTTONDOWN, &MainWindow::OnNcLButtonDown)
    ON_MESSAGE(WM_NCHITTEST, &MainWindow::OnNcHitTest)
    ON_MESSAGE(WM_NCPAINT, &MainWindow::OnNcPaint)
    ON_MESSAGE(WM_EXITSIZEMOVE, &MainWindow::OnExitSizeMove)
    ON_MESSAGE(WM_APP_OPEN_CONNECTIONS, &MainWindow::OnOpenConnectionsMessage)
    ON_MESSAGE(WM_APP_OPEN_STARTUP_CONNECTIONS, &MainWindow::OnOpenStartupConnectionsMessage)
    ON_MESSAGE(WM_APP_UPDATE_CHECK_COMPLETED, &MainWindow::OnUpdateCheckCompleted)
    ON_MESSAGE(WM_APP_UPDATE_DOWNLOAD_COMPLETED, &MainWindow::OnUpdateDownloadCompleted)
    ON_MESSAGE(WM_APP_UPDATE_DOWNLOAD_PROGRESS, &MainWindow::OnUpdateDownloadProgress)
    ON_MESSAGE(WM_DWMCOMPOSITIONCHANGED, &MainWindow::OnDwmCompositionChanged)
    ON_MESSAGE(WM_DPICHANGED, &MainWindow::OnDpiChanged)
    ON_MESSAGE(WM_POWERBROADCAST, &MainWindow::OnPowerBroadcast)
END_MESSAGE_MAP()

MainWindow::MainWindow() = default;

MainWindow::~MainWindow()
{
    if (m_updateCheckCancel)
        m_updateCheckCancel->cancel();
    if (m_updateCheckThread.joinable())
        m_updateCheckThread.join();
    if (m_updateDownloadCancel)
        m_updateDownloadCancel->cancel();
    if (m_updateDownloadThread.joinable())
        m_updateDownloadThread.join();
}

void MainWindow::setStartupConnectionNames(std::vector<std::wstring> connectionNames,
                                           std::vector<std::wstring> consoleConnectionNames)
{
    m_startupConnectionNames = std::move(connectionNames);
    m_startupConsoleConnectionNames = std::move(consoleConnectionNames);
}

BOOL MainWindow::OnCopyData(CWnd *, COPYDATASTRUCT *copyData)
{
    // A second launch of this front end forwards its known arguments here
    // (single_instance::forwardLaunchArguments); anything else is rejected.
    launch::LaunchArguments arguments;
    if (!single_instance::tryParseCopyData(copyData, arguments))
        return FALSE;

    single_instance::bringToForeground(GetSafeHwnd());
    const launch::ForwardedLaunchPlan plan =
        launch::forwardedLaunchPlan(arguments, AppPaths::isPortableMode());
    if (plan.warnPortableMismatch) {
        flatMessageBox(this,
                       L"RdpBox is already running without portable mode, so the "
                       L"forwarded --portable launch was ignored. Close RdpBox "
                       L"first to start it in portable mode.",
                       L"Portable mode", MB_OK | MB_ICONWARNING);
        return TRUE;
    }
    if (plan.openConnections) {
        openConnectionsByName(arguments.connectionNames);
        openConnectionsByName(arguments.consoleConnectionNames, true);
    }
    return TRUE;
}

bool MainWindow::createShell()
{
    static HBRUSH s_shellBrush = ::CreateSolidBrush(Win10Theme::kCaptionBg);
    const CString className = AfxRegisterWndClass(CS_DBLCLKS,
                                                  ::LoadCursor(nullptr, IDC_ARROW),
                                                  s_shellBrush,
                                                  AfxGetApp()->LoadIcon(IDI_APP_ICON));

    if (!CreateEx(0, className, L"RdpBox",
                  WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                  CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800,
                  nullptr, nullptr)) {
        return false;
    }

    single_instance::markMainWindow(GetSafeHwnd(), single_instance::FrontEnd::Mfc);
    SetWindowPos(nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    SetIcon(AfxGetApp()->LoadIcon(IDI_APP_ICON), TRUE);
    SetIcon(AfxGetApp()->LoadIcon(IDI_APP_ICON), FALSE);

    restoreWindowState();
    return true;
}

void MainWindow::OnSize(UINT type, int cx, int cy)
{
    CFrameWnd::OnSize(type, cx, cy);

    if (type == SIZE_MINIMIZED)
        return;

    refreshDwmFrame();
    layoutChildren();
    invalidateCaptionButtons();
    RedrawWindow(nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_FRAME | RDW_ALLCHILDREN | RDW_ERASE);

    if (ui::shouldPersistWindowStateOnSize(type, m_inMoveOrSizeLoop))
        saveWindowState();
}

bool MainWindow::confirmCloseWithActiveSessions()
{
    // Warn before closing the window while connections are live; their RDP
    // sessions end with the process.
    const std::size_t activeCount = m_sessionManager
        ? m_sessionManager->connectedProfileNames().size()
        : 0;
    const ui::MainWindowClosePlan plan = ui::closePlanForActiveSessionCount(activeCount);
    if (!plan.confirm)
        return true;
    return flatMessageBox(this, plan.message.c_str(), L"Active Connections",
                          MB_OKCANCEL | MB_ICONWARNING) == IDOK;
}

void MainWindow::OnClose()
{
    if (!m_skipCloseConfirmationOnce && !confirmCloseWithActiveSessions())
        return;
    m_skipCloseConfirmationOnce = false;

    KillTimer(kTabStatusTimerId);
    saveWindowState();
    DestroyWindow();
}

void MainWindow::OnActivate(UINT state, CWnd *otherWnd, BOOL minimized)
{
    CFrameWnd::OnActivate(state, otherWnd, minimized);

    if (!m_sessionManager)
        return;

    if (ui::shouldReleaseSessionKeysOnDeactivate(state)) {
        m_sessionManager->releaseActiveSessionKeys();
        return;
    }

    if (ui::shouldFocusActiveSessionOnActivate(state, minimized != FALSE))
        m_sessionManager->focusActiveSession();
}

void MainWindow::OnMainAbout()
{
    AboutDialog dialog(this);
    dialog.DoModal();
}

void MainWindow::OnMainCheckUpdate()
{
    // The download button is already past the check stage; a completion
    // message would only describe progress the title bar already shows.
    if (m_updateDownloadInFlight)
        return;

    // If a check is already running, startBackgroundUpdateCheck() is a no-op
    // and the pending flag routes that check's completion to a message box.
    m_manualUpdateCheckPending = true;
    startBackgroundUpdateCheck();
}

void MainWindow::OnMainShortcuts()
{
    ShortcutsDialog dialog(ui::currentMainWindowShortcuts(), this);
    if (dialog.DoModal() != IDOK)
        return;

    const ui::MainWindowShortcutSettings settings = dialog.settings();
    ui::setCurrentMainWindowShortcuts(settings);
    saveMainWindowShortcutSettings(settings);
}

BOOL MainWindow::PreTranslateMessage(MSG *msg)
{
    if (msg && m_captionTooltip.GetSafeHwnd())
        m_captionTooltip.RelayEvent(msg);

    if (msg && (msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN)) {
        if (msg->wParam == VK_ESCAPE && m_isFullScreen) {
            setFullScreen(false);
            return TRUE;
        }
        const auto shortcutAction = ui::shortcutActionForKey(
            msg->message,
            (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0,
            (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0,
            (GetAsyncKeyState(VK_MENU) & 0x8000) != 0,
            static_cast<unsigned int>(msg->wParam));
        switch (shortcutAction) {
        case ui::MainWindowShortcutAction::NewConnection:
                if (auto *sessionView = DYNAMIC_DOWNCAST(CRdpSessionView, GetFocus()))
                    sessionView->noteConsumedLocalShortcutKey(static_cast<unsigned int>(msg->wParam));
                SendMessage(WM_COMMAND, ID_MAIN_NEW, 0);
                return TRUE;
        case ui::MainWindowShortcutAction::OpenConnections:
                if (auto *sessionView = DYNAMIC_DOWNCAST(CRdpSessionView, GetFocus()))
                    sessionView->noteConsumedLocalShortcutKey(static_cast<unsigned int>(msg->wParam));
                openConnectionDialog();
                return TRUE;
        case ui::MainWindowShortcutAction::ToggleFullScreen:
                toggleFullScreen();
                return TRUE;
        case ui::MainWindowShortcutAction::None:
        default:
            break;
        }
    }

    return CFrameWnd::PreTranslateMessage(msg);
}

void MainWindow::applyUiFont()
{
    if (m_uiFont.GetSafeHandle())
        m_uiFont.DeleteObject();

    HFONT raw = Win10Theme::createUiFont(9);
    if (!raw)
        return;

    m_uiFont.Attach(raw);

    if (m_tabBar.GetSafeHwnd())
        m_tabBar.SetFont(&m_uiFont);
}
