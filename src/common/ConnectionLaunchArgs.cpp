#include "common/ConnectionLaunchArgs.h"

#include "Win32String.h"

#include <algorithm>
#include <cwctype>
#include <utility>



namespace
{
std::wstring trimWhitespace(std::wstring value)
{
    const auto first = std::find_if_not(value.begin(), value.end(), [](wchar_t ch) {
        return std::iswspace(ch) != 0;
    });
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](wchar_t ch) {
        return std::iswspace(ch) != 0;
    }).base();

    if (first >= last)
        return {};

    return std::wstring(first, last);
}
}

namespace launch
{
namespace
{
bool tryParsePrefixedNamesArgument(const std::wstring &argument,
                                   std::wstring_view prefix,
                                   std::vector<std::wstring> &connectionNames)
{
    if (argument.rfind(prefix, 0) != 0)
        return false;

    connectionNames = parseConnectionsArgumentValue(
        argument.substr(prefix.size()));
    return true;
}
}

bool tryParseConnectionsArgument(const std::wstring &argument,
                                 std::vector<std::wstring> &connectionNames)
{
    return tryParsePrefixedNamesArgument(argument, L"--connections=", connectionNames);
}

bool tryParseConsoleConnectionsArgument(const std::wstring &argument,
                                        std::vector<std::wstring> &connectionNames)
{
    return tryParsePrefixedNamesArgument(argument, L"--console-connections=", connectionNames);
}

LaunchArguments parseLaunchArguments(const std::vector<std::wstring> &arguments)
{
    LaunchArguments parsed;
    for (const std::wstring &argument : arguments) {
        if (argument == L"--portable") {
            parsed.portable = true;
            continue;
        }
        std::vector<std::wstring> names;
        if (tryParseConnectionsArgument(argument, names)) {
            parsed.connectionNames = std::move(names);
        } else if (tryParseConsoleConnectionsArgument(argument, names)) {
            parsed.consoleConnectionNames = std::move(names);
        }
        // Unknown arguments are ignored on purpose (see header).
    }
    return parsed;
}

std::vector<std::wstring> parseConnectionsArgumentValue(const std::wstring &value)
{
    std::vector<std::wstring> connectionNames;
    std::wstring current;
    for (wchar_t ch : value) {
        if (ch == L',') {
            const std::wstring trimmed = trimWhitespace(current);
            if (!trimmed.empty())
                connectionNames.push_back(trimmed);
            current.clear();
            continue;
        }
        current.push_back(ch);
    }

    const std::wstring trimmed = trimWhitespace(current);
    if (!trimmed.empty())
        connectionNames.push_back(trimmed);

    return connectionNames;
}

std::wstring buildConnectionsArgumentValue(const std::vector<std::wstring> &connectionNames)
{
    std::wstring value;
    for (const std::wstring &name : connectionNames) {
        const std::wstring trimmed = trimWhitespace(name);
        if (trimmed.empty())
            continue;

        if (!value.empty())
            value += L",";
        value += trimmed;
    }
    return value;
}

namespace
{
// Caps for the forwarded-launch payload: generous for real profile lists,
// small enough that a hostile WM_COPYDATA sender cannot make the receiver
// allocate or open unbounded work.
constexpr std::size_t kMaxForwardedPayloadChars = 65536;
constexpr std::size_t kMaxForwardedNames = 256;
constexpr std::size_t kMaxForwardedNameChars = 1024;

void appendForwardedNames(std::wstring &payload, const wchar_t *label,
                          const std::vector<std::wstring> &names)
{
    std::vector<std::wstring> kept;
    for (const std::wstring &name : names) {
        if (kept.size() >= kMaxForwardedNames)
            break;
        if (!name.empty() && name.size() <= kMaxForwardedNameChars
            && name.find(L'\0') == std::wstring::npos)
            kept.push_back(name);
    }
    payload += label;
    payload += L'=';
    payload += std::to_wstring(kept.size());
    payload += L'\n';
    for (const std::wstring &name : kept) {
        payload += std::to_wstring(name.size());
        payload += L':';
        payload += name;
        payload += L'\n';
    }
}

bool consumeForwardedLine(std::wstring_view &rest, std::wstring_view expected)
{
    if (rest.size() <= expected.size() || rest.substr(0, expected.size()) != expected
        || rest[expected.size()] != L'\n')
        return false;
    rest.remove_prefix(expected.size() + 1);
    return true;
}

bool parseForwardedCount(std::wstring_view &rest, const wchar_t *label, std::size_t &count)
{
    const std::wstring prefix = std::wstring(label) + L'=';
    if (rest.substr(0, prefix.size()) != prefix)
        return false;
    rest.remove_prefix(prefix.size());
    const std::size_t newline = rest.find(L'\n');
    if (newline == std::wstring_view::npos || newline == 0 || newline > 4)
        return false;
    count = 0;
    for (std::size_t i = 0; i < newline; ++i) {
        if (rest[i] < L'0' || rest[i] > L'9')
            return false;
        count = count * 10 + static_cast<std::size_t>(rest[i] - L'0');
    }
    if (count > kMaxForwardedNames)
        return false;
    rest.remove_prefix(newline + 1);
    return true;
}

bool parseForwardedNames(std::wstring_view &rest, const wchar_t *label,
                         std::vector<std::wstring> &names)
{
    std::size_t count = 0;
    if (!parseForwardedCount(rest, label, count))
        return false;
    names.clear();
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t colon = rest.find(L':');
        if (colon == std::wstring_view::npos || colon == 0 || colon > 5)
            return false;
        std::size_t length = 0;
        for (std::size_t j = 0; j < colon; ++j) {
            if (rest[j] < L'0' || rest[j] > L'9')
                return false;
            length = length * 10 + static_cast<std::size_t>(rest[j] - L'0');
        }
        if (length == 0 || length > kMaxForwardedNameChars)
            return false;
        rest.remove_prefix(colon + 1);
        if (rest.size() <= length || rest[length] != L'\n')
            return false;
        std::wstring name(rest.substr(0, length));
        if (name.find(L'\0') != std::wstring::npos)
            return false;
        names.push_back(std::move(name));
        rest.remove_prefix(length + 1);
    }
    return true;
}
}

std::wstring buildForwardedLaunchPayload(const LaunchArguments &arguments)
{
    std::wstring payload = L"RDPBOX-FORWARD-1\n";
    payload += arguments.portable ? L"portable=1\n" : L"portable=0\n";
    appendForwardedNames(payload, L"regular", arguments.connectionNames);
    appendForwardedNames(payload, L"console", arguments.consoleConnectionNames);
    return payload;
}

bool tryParseForwardedLaunchPayload(std::wstring_view payload, LaunchArguments &arguments)
{
    if (payload.empty() || payload.size() > kMaxForwardedPayloadChars)
        return false;
    std::wstring_view rest = payload;
    LaunchArguments parsed;
    if (!consumeForwardedLine(rest, L"RDPBOX-FORWARD-1"))
        return false;
    if (consumeForwardedLine(rest, L"portable=1")) {
        parsed.portable = true;
    } else if (!consumeForwardedLine(rest, L"portable=0")) {
        return false;
    }
    if (!parseForwardedNames(rest, L"regular", parsed.connectionNames))
        return false;
    if (!parseForwardedNames(rest, L"console", parsed.consoleConnectionNames))
        return false;
    if (!rest.empty())
        return false;
    arguments = std::move(parsed);
    return true;
}

ForwardedLaunchPlan forwardedLaunchPlan(const LaunchArguments &arguments, bool currentPortable)
{
    ForwardedLaunchPlan plan;
    plan.warnPortableMismatch = arguments.portable && !currentPortable;
    plan.openConnections = !plan.warnPortableMismatch;
    return plan;
}

std::wstring buildUpdateLaunchParams(const std::vector<RestorableSession> &sessions,
                                     bool portable)
{
    std::vector<std::wstring> regular;
    std::vector<std::wstring> console;
    for (const RestorableSession &session : sessions) {
        if (session.consoleSession)
            console.push_back(session.name);
        else
            regular.push_back(session.name);
    }
    std::wstring params;
    const auto appendParam = [&params](const std::wstring &param) {
        if (!params.empty())
            params += L' ';
        params += param;
    };
    if (portable)
        appendParam(L"--portable");
    const std::wstring regularValue = buildConnectionsArgumentValue(regular);
    if (!regularValue.empty())
        appendParam(L"--connections=\"" + regularValue + L'"');
    const std::wstring consoleValue = buildConnectionsArgumentValue(console);
    if (!consoleValue.empty())
        appendParam(L"--console-connections=\"" + consoleValue + L'"');
    return params;
}

std::wstring powerShellSingleQuotedLiteral(const std::wstring &value)
{
    std::wstring quoted;
    quoted.reserve(value.size() + 2);
    quoted.push_back(L'\'');
    for (wchar_t ch : value) {
        if (ch == L'\'')
            quoted += L"''";
        else
            quoted.push_back(ch);
    }
    quoted.push_back(L'\'');
    return quoted;
}

std::wstring buildPowerShellScriptCommandLine(const std::wstring &scriptPath)
{
    // powershell.exe parses -File with CommandLineToArgvW rules, so single
    // quotes are passed through literally and the path is rejected as invalid
    // ("The given path's format is not supported"). Double quotes are stripped.
    std::wstring commandLine =
        L"powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File \"";
    commandLine += scriptPath;
    commandLine += L'"';
    return commandLine;
}

std::string updateScriptUtf8(const std::wstring &script)
{
    // UTF-8 BOM: powershell.exe 5.1 reads BOM-less .ps1 as ANSI and corrupts
    // non-ASCII connection names, which breaks session restore after an update.
    std::string contents = "\xEF\xBB\xBF";
    contents += utf8FromWide(script);
    return contents;
}

namespace
{
// Get-Process -Name takes the image name without ".exe"; derive it from the
// exe being replaced so the Qt binary (RdpBoxQt.exe) is probed as RdpBoxQt,
// not the hard-coded RdpBox that made every Qt update report launch failure.
std::wstring updateProcessNameFromExePath(const std::wstring &exePath)
{
    const std::size_t slash = exePath.find_last_of(L"\\/");
    std::wstring name = slash == std::wstring::npos ? exePath : exePath.substr(slash + 1);
    const std::wstring suffix = L".exe";
    if (name.size() > suffix.size()) {
        std::wstring tail = name.substr(name.size() - suffix.size());
        for (wchar_t &ch : tail)
            ch = static_cast<wchar_t>(std::towlower(ch));
        if (tail == suffix)
            name.erase(name.size() - suffix.size());
    }
    static const wchar_t *const kAllowed =
        L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-";
    if (name.empty() || name.find_first_not_of(kAllowed) != std::wstring::npos)
        return L"RdpBox";
    return name;
}
}

std::wstring buildUpdateApplyScript(const std::wstring &downloadedPath,
                                    const std::wstring &currentExePath,
                                    const std::wstring &backupExePath,
                                    const std::wstring &launchParams,
                                    const std::wstring &scriptPath,
                                    const std::wstring &logPath)
{
    std::wstring script;
    script += L"$ErrorActionPreference = 'Stop'\n";
#ifdef _WIN32
    script += L"$pidToWait = " + std::to_wstring(::GetCurrentProcessId()) + L"\n";
#else
    script += L"$pidToWait = 0\n";
#endif
    script += L"$src = " + powerShellSingleQuotedLiteral(downloadedPath) + L"\n";
    script += L"$dst = " + powerShellSingleQuotedLiteral(currentExePath) + L"\n";
    script += L"$bak = " + powerShellSingleQuotedLiteral(backupExePath) + L"\n";
    script += L"$argsLine = " + powerShellSingleQuotedLiteral(launchParams) + L"\n";
    script += L"$log = " + powerShellSingleQuotedLiteral(logPath) + L"\n";
    script += L"function Log($message) { Add-Content -Path $log -Value $message }\n";
    script += L"Log \"==== $(Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff') ====\"\n";
    script += L"Log \"PID=$pidToWait\"\n";
    script += L"Log \"SRC=$src\"\n";
    script += L"Log \"DST=$dst\"\n";
    script += L"try {\n";
    // Bounded wait: if the user cancelled the close (or the app otherwise
    // stays up), abort instead of replacing the exe on some later,
    // unrelated exit without warning (issue #34 item 9). The front ends
    // confirm closing before spawning this script, so a healthy update
    // exits well inside the bound.
    script += L"  $waitDeadline = (Get-Date).AddSeconds(180)\n";
    script += L"  while (Get-Process -Id $pidToWait -ErrorAction SilentlyContinue) {\n";
    script += L"    if ((Get-Date) -gt $waitDeadline) { throw 'old process still running after 180s; update aborted' }\n";
    script += L"    Start-Sleep -Seconds 1\n";
    script += L"  }\n";
    script += L"  Log 'old process exited'\n";
    script += L"  $replaced = $false\n";
    script += L"  for ($i = 0; $i -lt 20; $i++) {\n";
    script += L"    try {\n";
    script += L"      if (Test-Path $bak) { Remove-Item -LiteralPath $bak -Force -ErrorAction SilentlyContinue; if (Test-Path $bak) { Log \"bak not removable (locked?): $bak\" } }\n";
    script += L"      if (Test-Path $dst) { Move-Item -LiteralPath $dst -Destination $bak -Force }\n";
    script += L"      Copy-Item -LiteralPath $src -Destination $dst -Force\n";
    script += L"      Log 'replacement complete'\n";
    script += L"      $replaced = $true\n";
    script += L"      break\n";
    script += L"    } catch {\n";
    script += L"      Log \"replace retry $i : $($_.Exception.Message)\"\n";
    script += L"      Start-Sleep -Seconds 1\n";
    script += L"      continue\n";
    script += L"    }\n";
    script += L"  }\n";
    script += L"  if (-not $replaced) { throw 'replacement failed' }\n";
    script += L"  Remove-Item -LiteralPath $src -Force -ErrorAction SilentlyContinue\n";
    script += L"  $launched = $false\n";
    script += L"  for ($i = 0; $i -lt 5; $i++) {\n";
    script += L"    try {\n";
    script += L"      if ([string]::IsNullOrWhiteSpace($argsLine)) {\n";
    script += L"        Log \"launching without args try $i\"\n";
    script += L"        $proc = Start-Process -FilePath $dst -PassThru\n";
    script += L"      } else {\n";
    script += L"        Log \"launching with args try $i : $argsLine\"\n";
    script += L"        $proc = Start-Process -FilePath $dst -ArgumentList $argsLine -PassThru\n";
    script += L"      }\n";
    script += L"      Start-Sleep -Seconds 1\n";
    script += L"      $p = Get-Process -Name "
        + powerShellSingleQuotedLiteral(updateProcessNameFromExePath(currentExePath))
        + L" -ErrorAction SilentlyContinue\n";
    script += L"      if (($proc -and -not $proc.HasExited) -or $p) {\n";
    script += L"        Log 'launch success'\n        $launched = $true\n";
    script += L"        break\n";
    script += L"      }\n";
    script += L"      Log 'launch retry'\n";
    script += L"    } catch {\n";
    script += L"      Log \"launch error $i : $($_.Exception.Message)\"\n";
    script += L"      Start-Sleep -Seconds 1\n";
    script += L"    }\n";
    script += L"  }\n";
    script += L"  if (-not $launched) { Log 'launch failed - update applied, start RdpBox manually' }\n";
    script += L"} catch {\n";
    script += L"  Log \"script error: $($_.Exception.Message)\"\n";
    script += L"} finally {\n";
    script += L"  Log 'script end'\n";
    script += L"  try {\n";
    script += L"    $scriptPath = $PSCommandPath\n";
    script += L"    Start-Process -FilePath 'powershell.exe' -WindowStyle Hidden -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command', \"Start-Sleep -Seconds 2; Remove-Item -LiteralPath '$scriptPath' -Force -ErrorAction SilentlyContinue\")\n";
    script += L"  } catch {\n";
    script += L"  }\n";
    script += L"}\n";
    return script;
}
}
