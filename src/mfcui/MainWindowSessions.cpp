#include "MainWindow.h"
#include "mfcui/DialogStyle.h"
#include "mfcui/FlatMessageDialog.h"

#include "common/AppPaths.h"
#include "common/profiles/Profile.h"
#include "common/profiles/ProfileRepository.h"
#include "mfcui/session/SessionManager.h"
#include "mfcui/ConnectionListDialog.h"
#include "common/ui/MainWindowSessionBehavior.h"
#include "common/ui/ConnectionListBehavior.h"
#include "common/ui/MainWindowShortcuts.h"
#include "common/ui/MainWindowTabBehavior.h"
#include "common/ui/ProfileEditBehavior.h"
#include "mfcui/ProfileEditDialog.h"
#include "mfcui/ShortcutsDialog.h"
#include "resources/resource.h"

#include <cstring>

namespace
{
void openProfileSession(SessionManager *sessionManager, const Profile &profile,
                        bool consoleSession = false)
{
    if (sessionManager && shouldOpenProfileSession(profile))
        sessionManager->openSession(profile, consoleSession);
}

ui::MainWindowConnectionInfo mainWindowConnectionInfo(const FreeRdpProcess::ConnectionInfo &info)
{
    return ui::MainWindowConnectionInfo{info.codecName, info.rtt, info.rttAvailable};
}

BrowserTabBar::TabStatus tabStatusFromMainWindowStatus(ui::MainWindowTabStatus status)
{
    switch (status) {
    case ui::MainWindowTabStatus::ConnectedGood:
        return BrowserTabBar::TabStatus::ConnectedGood;
    case ui::MainWindowTabStatus::ConnectedWarn:
        return BrowserTabBar::TabStatus::ConnectedWarn;
    case ui::MainWindowTabStatus::ConnectedBad:
        return BrowserTabBar::TabStatus::ConnectedBad;
    case ui::MainWindowTabStatus::Inactive:
    default:
        return BrowserTabBar::TabStatus::Inactive;
    }
}
}

int MainWindow::OnCreate(LPCREATESTRUCT createStruct)
{
    if (CFrameWnd::OnCreate(createStruct) == -1)
        return -1;

    ui::setCurrentMainWindowShortcuts(loadMainWindowShortcutSettings());

    const std::wstring profilesPath = AppPaths::profilesFilePath();
    if (profilesPath.empty())
        return -1;

    m_profileRepository = std::make_unique<ProfileRepository>(profilesPath);

    if (!m_tabBar.create(this, CRect(0, 0, 100, 100), 1))
        return -1;

    m_logoIcon = AfxGetApp()->LoadIcon(IDI_APP_ICON);

    m_tabBar.setSelectionChangedCallback([this](int index) {
        if (m_sessionManager)
            m_sessionManager->activateTab(index);
    });

    m_tabBar.setCloseRequestedCallback([this](int index) {
        if (!m_sessionManager)
            return;

        const ui::MainWindowTabClosePlan plan =
            ui::tabClosePlanForSessionId(m_sessionManager->sessionIdByTabIndex(index));
        if (plan.closeSession)
            m_sessionManager->closeSession(plan.sessionId);
        if (plan.refreshTabStatuses)
            refreshTabStatuses();
    });

    m_tabBar.setTabReorderedCallback([this](int fromIndex, int toIndex) {
        if (!m_sessionManager)
            return;
        m_sessionManager->moveSession(fromIndex, toIndex);
    });

    m_tabBar.setTooltipCallback([this](int tabIndex) -> std::wstring {
        if (!m_sessionManager)
            return {};

        const auto info = m_sessionManager->connectionInfoForTab(tabIndex);
        if (info.codecName.empty())
            return {};

        return ui::tabTooltipText(mainWindowConnectionInfo(info));
    });

    if (!m_sessionHost.create(this, CRect(0, 0, 100, 100), 2))
        return -1;

    applyUiFont();
    m_sessionManager = std::make_unique<SessionManager>(&m_tabBar, &m_sessionHost, m_profileRepository.get());
    m_sessionManager->setSessionConnectedCallback([this](const std::string &, const Profile &profile) {
        const ui::MainWindowConnectionCompletedPlan plan =
            ui::connectionCompletedPlan(profile, m_isFullScreen);
        if (plan.enterFullScreen)
            setFullScreen(true);
        if (plan.refreshTabStatuses)
            refreshTabStatuses();
    });

    layoutChildren();
    refreshDwmFrame();
    SetTimer(kTabStatusTimerId, 2000, nullptr);
    if (!m_captionTooltip.GetSafeHwnd()) {
        m_captionTooltip.Create(this, TTS_NOPREFIX | TTS_ALWAYSTIP);
        DialogStyle::styleTooltip(m_captionTooltip);
        m_captionTooltip.SetMaxTipWidth(500);
        m_captionTooltip.AddTool(this, L"");
        m_captionTooltip.Activate(TRUE);
    }
    SetTimer(kUpdateCheckTimerId, 24 * 60 * 60 * 1000u, nullptr);
    startBackgroundUpdateCheck();
    return 0;
}

void MainWindow::OnDestroy()
{
    KillTimer(kUpdateCheckTimerId);
    if (m_sessionManager) {
        m_sessionManager->closeAllSessions();
        m_sessionManager.reset();
    }

    m_profileRepository.reset();
    CFrameWnd::OnDestroy();
    PostQuitMessage(0);
}

void MainWindow::OnOpenConnections()
{
    openConnectionDialog();
}

void MainWindow::OnMainNew()
{
    if (!m_profileRepository)
        return;

    ProfileEditDialog dialog(this);
    dialog.setExistingNames(existingProfileNames());
    if (dialog.DoModal() != IDOK)
        return;

    if (!m_profileRepository->addProfile(dialog.profile())) {
        CString message;
        message.Format(L"Connection name \"%s\" already exists.", dialog.profile().name.c_str());
        flatMessageBox(this, message, L"Duplicate Connection Name", MB_OK | MB_ICONWARNING);
        return;
    }

    openProfileSession(m_sessionManager.get(), m_profileRepository->profileByName(dialog.profile().name));
}

std::vector<std::wstring> MainWindow::existingProfileNames() const
{
    std::vector<std::wstring> names;
    if (m_profileRepository) {
        for (const Profile &profile : m_profileRepository->profiles())
            names.push_back(profile.name);
    }
    return names;
}

void MainWindow::editProfileForSession(const std::string &sessionId)
{
    if (!m_profileRepository || !m_sessionManager)
        return;

    const int index = [&] {
        for (int i = 0; i < m_tabBar.tabCount(); ++i) {
            if (m_sessionManager->sessionIdByTabIndex(i) == sessionId)
                return i;
        }
        return -1;
    }();
    if (index < 0)
        return;

    const std::wstring currentName = m_sessionManager->profileNameByTabIndex(index);
    const Profile before = m_profileRepository->profileByName(currentName);
    if (!before.isValid())
        return;

    ProfileEditDialog dialog(this);
    dialog.setProfile(before);
    dialog.setExistingNames(existingProfileNames());
    if (dialog.DoModal() != IDOK)
        return;

    const Profile profile = dialog.profile();
    if (!m_profileRepository->updateProfile(currentName, profile)) {
        CString message;
        message.Format(L"Connection name \"%s\" already exists.", profile.name.c_str());
        flatMessageBox(this, message, L"Duplicate Connection Name", MB_OK | MB_ICONWARNING);
        return;
    }

    // The session reconnects from its own snapshot, not the repository.
    m_sessionManager->updateSessionProfile(sessionId, profile);

    if (profileConnectionFieldsChanged(before, profile)) {
        if (flatMessageBox(this, L"Connection settings changed. Reconnect now to apply them?",
                       L"Connection", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            m_sessionManager->reconnectSession(sessionId);
        }
    }
}

void MainWindow::duplicateProfileByName(const std::wstring &name)
{
    if (!m_profileRepository)
        return;

    const Profile source = m_profileRepository->profileByName(name);
    if (!source.isValid())
        return;

    const Profile duplicate = duplicateProfileDraft(source, existingProfileNames());
    if (!m_profileRepository->addProfile(duplicate)) {
        CString message;
        message.Format(L"Connection name \"%s\" already exists.", duplicate.name.c_str());
        flatMessageBox(this, message, L"Duplicate Connection Name", MB_OK | MB_ICONWARNING);
    }
}

void MainWindow::OnContextMenu(CWnd *window, CPoint point)
{
    if (!window || window->GetSafeHwnd() != m_tabBar.GetSafeHwnd()) {
        CFrameWnd::OnContextMenu(window, point);
        return;
    }

    if (!m_sessionManager)
        return;

    const int index = m_tabBar.hitTestTabAtScreenPoint(point);
    if (index < 0)
        return;

    const std::string sessionId = m_sessionManager->sessionIdByTabIndex(index);
    const bool hasTab = !sessionId.empty();
    const std::wstring profileName = m_sessionManager->profileNameByTabIndex(index);
    const Profile profile = m_profileRepository
        ? m_profileRepository->profileByName(profileName)
        : Profile{};

    CMenu menu;
    menu.CreatePopupMenu();
    const ui::TabContextMenuState menuState = ui::tabContextMenuState(
        index, m_tabBar.selectedIndex(), hasTab, m_isFullScreen,
        profile.isValid());
    menu.AppendMenu(MF_STRING | (menuState.fullScreenEnabled ? MF_ENABLED : MF_GRAYED),
                    ID_TAB_FULLSCREEN,
                    menuState.fullScreenText.c_str());
    menu.AppendMenu(MF_SEPARATOR);
    menu.AppendMenu(MF_STRING | (menuState.editEnabled ? MF_ENABLED : MF_GRAYED),
                    ID_TAB_EDIT,
                    L"Edit Connection...");
    menu.AppendMenu(MF_STRING | (menuState.duplicateEnabled ? MF_ENABLED : MF_GRAYED),
                    ID_TAB_DUPLICATE,
                    L"Duplicate");
    menu.AppendMenu(MF_STRING | (menuState.copyAddressEnabled ? MF_ENABLED : MF_GRAYED),
                    ID_TAB_COPY_ADDRESS,
                    menuState.copyAddressText.c_str());
    menu.AppendMenu(MF_STRING | (menuState.openConsoleEnabled ? MF_ENABLED : MF_GRAYED),
                    ID_TAB_OPEN_CONSOLE,
                    L"Open console session");
    menu.AppendMenu(MF_SEPARATOR);
    menu.AppendMenu(MF_STRING | (menuState.reconnectEnabled ? MF_ENABLED : MF_GRAYED),
                    ID_TAB_RECONNECT,
                    L"Reconnect");
    menu.AppendMenu(MF_STRING | (menuState.closeEnabled ? MF_ENABLED : MF_GRAYED),
                    ID_TAB_CLOSE,
                    L"Close");

    const UINT command = ::TrackPopupMenuEx(menu.GetSafeHmenu(),
                                            TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN,
                                            point.x, point.y,
                                            GetSafeHwnd(),
                                            nullptr);
    switch (ui::tabContextCommandForMenuId(command, hasTab)) {
    case ui::TabContextCommand::ToggleFullScreen:
        toggleFullScreen();
        break;
    case ui::TabContextCommand::Edit:
        editProfileForSession(sessionId);
        break;
    case ui::TabContextCommand::Duplicate:
        duplicateProfileByName(profileName);
        break;
    case ui::TabContextCommand::CopyAddress: {
        const std::wstring text = profileCopyText(profile);
        // Another process may hold the clipboard briefly; retry like the
        // session clipboard backend does instead of silently dropping the
        // copy. SetClipboardData takes ownership only on success - free the
        // HGLOBAL when it fails instead of leaking it.
        bool opened = false;
        for (int attempt = 0; attempt < 10 && !text.empty(); ++attempt) {
            if (::OpenClipboard(GetSafeHwnd())) {
                opened = true;
                break;
            }
            ::Sleep(10);
        }
        if (opened) {
            ::EmptyClipboard();
            const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
            if (HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, bytes)) {
                if (void *dest = ::GlobalLock(memory)) {
                    memcpy(dest, text.c_str(), bytes);
                    ::GlobalUnlock(memory);
                    if (!::SetClipboardData(CF_UNICODETEXT, memory))
                        ::GlobalFree(memory);
                } else {
                    ::GlobalFree(memory);
                }
            }
            ::CloseClipboard();
        }
        break;
    }
    case ui::TabContextCommand::OpenConsole: {
        // New tab from this session's snapshot, console/admin flag set;
        // the original tab is untouched and both can stay connected.
        const Profile snapshot = m_sessionManager->profileByTabIndex(index);
        if (snapshot.isValid())
            m_sessionManager->openSession(snapshot, true);
        break;
    }
    case ui::TabContextCommand::Reconnect: {
        const ui::MainWindowTabReconnectPlan plan = ui::tabReconnectPlanForSessionId(sessionId);
        if (plan.reconnectSession)
            m_sessionManager->reconnectSession(plan.sessionId);
        break;
    }
    case ui::TabContextCommand::Close: {
        const ui::MainWindowTabClosePlan plan = ui::tabClosePlanForSessionId(sessionId);
        if (plan.closeSession)
            m_sessionManager->closeSession(plan.sessionId);
        if (plan.refreshTabStatuses)
            refreshTabStatuses();
        break;
    }
    case ui::TabContextCommand::None:
    default:
        break;
    }
}

LRESULT MainWindow::OnExitSizeMove(WPARAM, LPARAM)
{
    const ui::MainWindowExitSizeMovePlan plan =
        ui::exitSizeMovePlan(m_inMoveOrSizeLoop, static_cast<bool>(m_sessionManager));
    m_inMoveOrSizeLoop = false;

    if (m_sessionManager && plan.clearResizeSuppression)
        m_sessionManager->setResizeSuppressed(false);
    if (m_sessionManager && plan.flushPendingResize)
        m_sessionManager->flushPendingResize();

    if (plan.persistWindowState)
        saveWindowState();

    return 0;
}

LRESULT MainWindow::OnOpenConnectionsMessage(WPARAM, LPARAM)
{
    openConnectionDialog();
    return 0;
}

LRESULT MainWindow::OnOpenStartupConnectionsMessage(WPARAM, LPARAM)
{
    openConnectionsByName(m_startupConnectionNames);
    openConnectionsByName(m_startupConsoleConnectionNames, true);
    return 0;
}

LRESULT MainWindow::OnPowerBroadcast(WPARAM wParam, LPARAM)
{
    const ui::MainWindowPowerBroadcastPlan plan =
        ui::powerBroadcastPlan(static_cast<unsigned int>(wParam), static_cast<bool>(m_sessionManager));
    if (plan.handleHostResume)
        m_sessionManager->handleHostResume();

    return TRUE;
}

void MainWindow::openConnectionDialog()
{
    if (!m_profileRepository)
        return;

    ConnectionListDialog dialog(m_profileRepository.get(),
                                [this]() -> std::vector<ConnectionSessionState> {
                                    return m_sessionManager
                                        ? m_sessionManager->profileSessionStates()
                                        : std::vector<ConnectionSessionState>{};
                                },
                                this);
    dialog.setProfileEditedCallback(
        [this](const Profile &before, const Profile &profile) {
            if (!m_sessionManager)
                return;
            const std::string sessionId =
                m_sessionManager->updateSessionProfileByName(before.name, profile);
            if (!sessionId.empty() && profileConnectionFieldsChanged(before, profile)) {
                if (flatMessageBox(this, L"Connection settings changed. Reconnect now to apply them?",
                               L"Connection", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    m_sessionManager->reconnectSession(sessionId);
                }
            }
        });
    if (dialog.DoModal() != IDOK)
        return;

    const std::vector<std::wstring> profileNames = dialog.selectedProfileNames();
    openConnectionsByName(profileNames);
}

void MainWindow::openConnectionsByName(const std::vector<std::wstring> &connectionNames,
                                       bool consoleSession)
{
    if (!m_profileRepository)
        return;

    const ui::MainWindowOpenPlan plan =
        ui::openPlanForConnectionNames(connectionNames, m_profileRepository->profiles());
    for (const Profile &profile : plan.profilesToOpen)
        openProfileSession(m_sessionManager.get(), profile, consoleSession);
}

void MainWindow::refreshTabStatuses()
{
    if (!m_sessionManager)
        return;

    const int count = m_tabBar.tabCount();
    for (int i = 0; i < count; ++i) {
        BrowserTabBar::TabStatusInfo status;
        const auto info = m_sessionManager->connectionInfoForTab(i);
        status.status = tabStatusFromMainWindowStatus(
            ui::tabStatusForConnection(m_sessionManager->isTabConnected(i),
                                       mainWindowConnectionInfo(info)));

        m_tabBar.setTabStatus(i, status);
    }
}

void MainWindow::OnTimer(UINT_PTR timerId)
{
    if (timerId == kTabStatusTimerId) {
        refreshTabStatuses();
        return;
    }
    if (timerId == kUpdateCheckTimerId) {
        startBackgroundUpdateCheck();
        return;
    }

    CFrameWnd::OnTimer(timerId);
}
