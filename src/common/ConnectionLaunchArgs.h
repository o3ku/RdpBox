#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace launch
{
// The only command-line arguments either front end understands. Anything
// else is ignored, and single-instance forwarding (WM_COPYDATA) carries
// exactly this struct - never the raw command line - so a second launch
// cannot smuggle arbitrary arguments into the running instance.
struct LaunchArguments
{
    bool portable = false;
    std::vector<std::wstring> connectionNames;
    std::vector<std::wstring> consoleConnectionNames;
};

// One open tab to restore after an update, console tabs included.
struct RestorableSession
{
    std::wstring name;
    bool consoleSession = false;
};

bool tryParseConnectionsArgument(const std::wstring &argument,
                                 std::vector<std::wstring> &connectionNames);
bool tryParseConsoleConnectionsArgument(const std::wstring &argument,
                                        std::vector<std::wstring> &connectionNames);
// Arguments excluding the program name; unknown arguments are ignored and
// a repeated --connections=/--console-connections= replaces the earlier one
// (the long-standing startup behaviour).
LaunchArguments parseLaunchArguments(const std::vector<std::wstring> &arguments);

// Length-prefixed WM_COPYDATA payload for LaunchArguments. The parser is
// strict (size/count/name-length caps, exact framing) because the payload
// crosses a process boundary: malformed input is rejected whole.
std::wstring buildForwardedLaunchPayload(const LaunchArguments &arguments);
bool tryParseForwardedLaunchPayload(std::wstring_view payload, LaunchArguments &arguments);

struct ForwardedLaunchPlan
{
    bool openConnections = false;
    // --portable cannot be applied to an already-running instance (its data
    // root and loaded profiles are fixed); opening the named profiles from
    // the wrong profile set could connect to the wrong host, so the launch
    // is refused with a warning instead.
    bool warnPortableMismatch = false;
};
ForwardedLaunchPlan forwardedLaunchPlan(const LaunchArguments &arguments, bool currentPortable);

// The argument string the update-apply script relaunches with, e.g.
// --portable --connections="a,b" --console-connections="c".
std::wstring buildUpdateLaunchParams(const std::vector<RestorableSession> &sessions,
                                     bool portable);
std::vector<std::wstring> parseConnectionsArgumentValue(const std::wstring &value);
std::wstring buildConnectionsArgumentValue(const std::vector<std::wstring> &connectionNames);
std::wstring powerShellSingleQuotedLiteral(const std::wstring &value);
std::wstring buildPowerShellScriptCommandLine(const std::wstring &scriptPath);
std::string updateScriptUtf8(const std::wstring &script);
std::wstring buildUpdateApplyScript(const std::wstring &downloadedPath,
                                    const std::wstring &currentExePath,
                                    const std::wstring &backupExePath,
                                    const std::wstring &launchParams,
                                    const std::wstring &scriptPath,
                                    const std::wstring &logPath);
}
