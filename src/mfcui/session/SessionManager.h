#pragma once

#include "common/profiles/Profile.h"
#include "common/rdp/FreeRdpProcess.h"
#include "common/ui/ConnectionListBehavior.h"
#include "mfcui/session/SessionCollectionBehavior.h"
#include "mfcui/session/SessionManagerInterfaces.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

class BrowserTabBar;
class CWnd;
class ProfileRepository;

class SessionManager
{
public:
    using SessionConnectedCallback = std::function<void(const std::string &, const Profile &)>;

    SessionManager(BrowserTabBar *tabBar, CWnd *sessionHost, ProfileRepository *repository);
    SessionManager(ISessionTabs *tabs,
                   ISessionHost *host,
                   ISessionViewFactory *viewFactory,
                   ProfileRepository *repository = nullptr);
    ~SessionManager();

    // consoleSession opens an additional console/admin tab for the same
    // profile; it coexists with the regular tab instead of activating it.
    std::string openSession(const Profile &profile, bool consoleSession = false);
    void closeSession(const std::string &sessionId);
    void reconnectSession(const std::string &sessionId);
    void closeAllSessions();
    void activateTab(int index);
    void focusActiveSession();
    // Releases every held key in every session (the main window deactivated).
    // Releases every held key in every session (the main window deactivated).
    void releaseActiveSessionKeys();
    void layoutSessions();
    void setResizeSuppressed(bool suppressed);
    void flushPendingResize();
    void handleHostResume();
    void setSessionConnectedCallback(SessionConnectedCallback callback);
    bool moveSession(int fromIndex, int toIndex);

    std::string sessionIdByTabIndex(int index) const;
    std::wstring profileNameByTabIndex(int index) const;
    // The tab session's own profile snapshot (what Open console reuses).
    Profile profileByTabIndex(int index) const;
    // Hands an edited profile to the open session (snapshot + tab title),
    // matched by session id or by the name it was opened with.
    void updateSessionProfile(const std::string &sessionId, const Profile &profile);
    // Returns the updated session's id, or empty when no session has oldName.
    std::string updateSessionProfileByName(const std::wstring &oldName, const Profile &profile);
    bool hasOpenSessions() const;

    FreeRdpProcess::ConnectionInfo connectionInfoForTab(int index) const;
    bool isTabConnected(int index) const;
    std::vector<std::wstring> connectedProfileNames() const;
    std::vector<ConnectionSessionState> profileSessionStates() const;
    std::vector<std::wstring> openProfileNames() const;
    std::vector<launch::RestorableSession> restorableSessions() const;

private:
    struct Session
    {
        std::string id;
        std::wstring profileName;
        bool consoleSession = false;
        std::unique_ptr<ISessionView> view;
    };

    int indexOfSession(const std::string &sessionId) const;
    std::vector<SessionSnapshot> snapshots() const;
    void showSessionAtIndex(int index);
    void touchLastConnectedAt(const std::string &sessionId);

    std::unique_ptr<ISessionTabs> m_ownedTabs;
    std::unique_ptr<ISessionHost> m_ownedHost;
    std::unique_ptr<ISessionViewFactory> m_ownedViewFactory;
    ISessionTabs *m_tabs = nullptr;
    ISessionHost *m_host = nullptr;
    ISessionViewFactory *m_viewFactory = nullptr;
    ProfileRepository *m_repository = nullptr;
    std::vector<Session> m_sessions;
    SessionConnectedCallback m_sessionConnectedCallback;
};
