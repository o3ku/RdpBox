#pragma once

#include "common/profiles/Profile.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ui
{
struct MainWindowOpenPlan
{
    std::vector<Profile> profilesToOpen;
};

struct MainWindowTabClosePlan
{
    bool closeSession = false;
    bool refreshTabStatuses = false;
    std::string sessionId;
};

struct MainWindowTabReconnectPlan
{
    bool reconnectSession = false;
    std::string sessionId;
};

struct MainWindowConnectionCompletedPlan
{
    bool enterFullScreen = false;
    bool refreshTabStatuses = false;
};

struct MainWindowExitSizeMovePlan
{
    bool clearResizeSuppression = false;
    bool flushPendingResize = false;
    bool persistWindowState = false;
};

struct MainWindowPowerBroadcastPlan
{
    bool handleHostResume = false;
};

// What asking for a session tab that may already exist should do. A live
// (connecting/connected) tab is only activated; an ended one is reconnected
// in place instead of being a silent no-op (Qt sidebar, issue #34 item 3).
enum class SessionTabOpenAction
{
    Create,
    Activate,
    ReconnectEnded,
};

// Close confirmation shared by both front ends (issue #34 item 4): only
// connected sessions count, matching the MFC wording/semantics; a tab that
// is still connecting or already finished does not block the close.
struct MainWindowClosePlan
{
    bool confirm = false;
    std::size_t activeCount = 0;
    std::wstring message;
};
}

std::vector<Profile> validProfilesForConnectionNames(const std::vector<std::wstring> &connectionNames,
                                                     const std::vector<Profile> &availableProfiles);

bool shouldOpenProfileSession(const Profile &profile);

namespace ui
{
MainWindowOpenPlan openPlanForConnectionNames(const std::vector<std::wstring> &connectionNames,
                                              const std::vector<Profile> &availableProfiles);

MainWindowTabClosePlan tabClosePlanForSessionId(const std::string &sessionId);

MainWindowTabReconnectPlan tabReconnectPlanForSessionId(const std::string &sessionId);

MainWindowConnectionCompletedPlan connectionCompletedPlan(const Profile &profile,
                                                          bool currentlyFullScreen);

MainWindowExitSizeMovePlan exitSizeMovePlan(bool inMoveOrSizeLoop, bool hasSessionManager);

MainWindowPowerBroadcastPlan powerBroadcastPlan(unsigned int eventCode, bool hasSessionManager);

SessionTabOpenAction sessionTabOpenAction(bool hasExistingTab, bool existingEnded);

MainWindowClosePlan closePlanForActiveSessionCount(std::size_t activeCount);
}
