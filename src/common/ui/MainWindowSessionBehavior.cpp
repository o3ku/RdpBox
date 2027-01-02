#include "MainWindowSessionBehavior.h"

#include "common/NativeTypes.h"

#include <algorithm>
#include <cwctype>

std::vector<Profile> validProfilesForConnectionNames(const std::vector<std::wstring> &connectionNames,
                                                     const std::vector<Profile> &availableProfiles)
{
    std::vector<Profile> profiles;
    profiles.reserve(connectionNames.size());

    for (const std::wstring &name : connectionNames) {
        const auto it = std::find_if(availableProfiles.begin(), availableProfiles.end(),
            [&](const Profile &profile) { return profileNamesEqual(profile.name, name); });
        if (it != availableProfiles.end() && it->isValid())
            profiles.push_back(*it);
    }

    return profiles;
}

bool shouldOpenProfileSession(const Profile &profile)
{
    return profile.isValid();
}

namespace ui
{
MainWindowOpenPlan openPlanForConnectionNames(const std::vector<std::wstring> &connectionNames,
                                              const std::vector<Profile> &availableProfiles)
{
    MainWindowOpenPlan plan;
    plan.profilesToOpen = validProfilesForConnectionNames(connectionNames, availableProfiles);
    return plan;
}

MainWindowTabClosePlan tabClosePlanForSessionId(const std::string &sessionId)
{
    MainWindowTabClosePlan plan;
    if (sessionId.empty())
        return plan;

    plan.closeSession = true;
    plan.refreshTabStatuses = true;
    plan.sessionId = sessionId;
    return plan;
}

MainWindowTabReconnectPlan tabReconnectPlanForSessionId(const std::string &sessionId)
{
    MainWindowTabReconnectPlan plan;
    if (sessionId.empty())
        return plan;

    plan.reconnectSession = true;
    plan.sessionId = sessionId;
    return plan;
}

MainWindowConnectionCompletedPlan connectionCompletedPlan(const Profile &profile,
                                                          bool currentlyFullScreen)
{
    MainWindowConnectionCompletedPlan plan;
    plan.enterFullScreen = profile.fullScreenOnConnect && !currentlyFullScreen;
    plan.refreshTabStatuses = true;
    return plan;
}

MainWindowExitSizeMovePlan exitSizeMovePlan(bool inMoveOrSizeLoop, bool hasSessionManager)
{
    MainWindowExitSizeMovePlan plan;
    plan.clearResizeSuppression = hasSessionManager;
    plan.flushPendingResize = hasSessionManager;
    plan.persistWindowState = inMoveOrSizeLoop;
    return plan;
}

MainWindowPowerBroadcastPlan powerBroadcastPlan(unsigned int eventCode, bool hasSessionManager)
{
    MainWindowPowerBroadcastPlan plan;
    plan.handleHostResume = hasSessionManager
        && (eventCode == PBT_APMRESUMEAUTOMATIC || eventCode == PBT_APMRESUMESUSPEND);
    return plan;
}

SessionTabOpenAction sessionTabOpenAction(bool hasExistingTab, bool existingEnded)
{
    if (!hasExistingTab)
        return SessionTabOpenAction::Create;
    return existingEnded ? SessionTabOpenAction::ReconnectEnded
                         : SessionTabOpenAction::Activate;
}

MainWindowClosePlan closePlanForActiveSessionCount(std::size_t activeCount)
{
    MainWindowClosePlan plan;
    plan.activeCount = activeCount;
    plan.confirm = activeCount > 0;
    if (plan.confirm) {
        plan.message = std::to_wstring(activeCount)
            + L" connection(s) are still active. Close RdpBox anyway?";
    }
    return plan;
}
}
