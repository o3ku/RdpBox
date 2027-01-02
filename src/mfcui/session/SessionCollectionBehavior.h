#pragma once

#include "common/ConnectionLaunchArgs.h"

#include <string>
#include <vector>

struct SessionSnapshot
{
    std::string id;
    std::wstring profileName;
    bool connected = false;
    bool consoleSession = false;
};

std::string sessionIdAtTabIndex(const std::vector<SessionSnapshot> &sessions, int index);

std::vector<std::wstring> openProfileNamesForSessions(const std::vector<SessionSnapshot> &sessions);

std::vector<std::wstring> connectedProfileNamesForSessions(const std::vector<SessionSnapshot> &sessions);

// Every open tab in tab order, console tabs flagged, for update restore.
std::vector<launch::RestorableSession> restorableSessionsForSessions(
    const std::vector<SessionSnapshot> &sessions);
