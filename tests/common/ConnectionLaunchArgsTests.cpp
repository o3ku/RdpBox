#include <cassert>

#include "common/ConnectionLaunchArgs.h"

int main()
{
    {
        const std::vector<std::wstring> names =
            launch::parseConnectionsArgumentValue(L"alpha,beta,gamma");
        assert(names.size() == 3);
        assert(names[0] == L"alpha");
        assert(names[1] == L"beta");
        assert(names[2] == L"gamma");
    }

    {
        const std::vector<std::wstring> names =
            launch::parseConnectionsArgumentValue(L" alpha ,  beta  ,, gamma ");
        assert(names.size() == 3);
        assert(names[0] == L"alpha");
        assert(names[1] == L"beta");
        assert(names[2] == L"gamma");
    }

    {
        std::vector<std::wstring> names;
        assert(launch::tryParseConnectionsArgument(L"--connections=left,right", names));
        assert(names.size() == 2);
        assert(names[0] == L"left");
        assert(names[1] == L"right");
        assert(!launch::tryParseConnectionsArgument(L"--portable", names));
    }

    {
        const std::wstring value = launch::buildConnectionsArgumentValue({
            L" alpha ",
            L"",
            L"beta",
            L" gamma"
        });
        assert(value == L"alpha,beta,gamma");
    }

    {
        assert(launch::powerShellSingleQuotedLiteral(L"plain") == L"'plain'");
        assert(launch::powerShellSingleQuotedLiteral(L"it's") == L"'it''s'");
        assert(launch::powerShellSingleQuotedLiteral(L"--connections=\"a b,c\"")
               == L"'--connections=\"a b,c\"'");
        assert(launch::powerShellSingleQuotedLiteral(L"\u6d4b\u8bd5\u673a204")
               == L"'\u6d4b\u8bd5\u673a204'");
    }

    {
        // -File must receive a double-quoted path: powershell.exe treats single
        // quotes as ordinary characters and rejects the whole script path.
        const std::wstring commandLine = launch::buildPowerShellScriptCommandLine(
            L"C:\\Users\\A B\\AppData\\Roaming\\RdpBox\\updates\\apply-update-42.ps1");
        assert(commandLine.rfind(L"powershell.exe ", 0) == 0);
        assert(commandLine.find(L"-File \"C:\\Users\\A B\\AppData\\Roaming\\RdpBox\\updates\\apply-update-42.ps1\"")
               != std::wstring::npos);
        assert(commandLine.find(L"-File '") == std::wstring::npos);
    }

    {
        const std::string script = launch::updateScriptUtf8(L"$s = '\u6d4b\u8bd5\u673a204'\n");
        assert(script.size() >= 3);
        assert(static_cast<unsigned char>(script[0]) == 0xEF);
        assert(static_cast<unsigned char>(script[1]) == 0xBB);
        assert(static_cast<unsigned char>(script[2]) == 0xBF);
        // UTF-8 bytes of U+6D4B survive after the BOM
        assert(script.find("\xE6\xB5\x8B") == 3 + 6);
    }

    {
        const std::wstring script = launch::buildUpdateApplyScript(
            L"C:\\upd\\RdpBox-v2.exe", L"C:\\App\\RdpBox.exe",
            L"C:\\App\\RdpBox.exe.bak",
            L"--portable --connections=\"\u6d4b\u8bd5\u673a204,dev box\"",
            L"C:\\upd\\apply-update-42.ps1", L"C:\\upd\\update-apply.log");
        assert(script.find(L"-LiteralPath $bak") != std::wstring::npos);
        assert(script.find(L"Move-Item -LiteralPath $dst") != std::wstring::npos);
        // Bounded wait, not Wait-Process: a cancelled close must not leave
        // the script armed for a later exit.
        assert(script.find(L"Wait-Process") == std::wstring::npos);
        assert(script.find(L"AddSeconds(180)") != std::wstring::npos);
        assert(script.find(L"update aborted") != std::wstring::npos);
        assert(script.find(L"-PassThru") != std::wstring::npos);
        assert(script.find(L"Get-Process -Name 'RdpBox'") != std::wstring::npos);
        assert(script.find(L"$argsLine = '--portable --connections=\"\u6d4b\u8bd5\u673a204,dev box\"'") != std::wstring::npos);
        assert(script.find(L"Remove-Item -LiteralPath '$scriptPath'") != std::wstring::npos);
        // The swap must be judged by an explicit success flag: $dst exists in
        // both outcomes, so Test-Path reported a locked-bak failure as success
        // and deleted the downloaded update.
        assert(script.find(L"$replaced = $true") != std::wstring::npos);
        assert(script.find(L"if (-not $replaced) { throw 'replacement failed' }") != std::wstring::npos);
        assert(script.find(L"if (-not $launched)") != std::wstring::npos);

        // The Qt binary is probed under its own process name.
        const std::wstring qtScript = launch::buildUpdateApplyScript(
            L"C:\\upd\\RdpBoxQt-v2.exe", L"C:\\App\\RdpBoxQt.exe",
            L"C:\\App\\RdpBoxQt.exe.bak", L"",
            L"C:\\upd\\apply-update-42.ps1", L"C:\\upd\\update-apply.log");
        assert(qtScript.find(L"Get-Process -Name 'RdpBoxQt'") != std::wstring::npos);
        assert(qtScript.find(L"Get-Process -Name 'RdpBox'") == std::wstring::npos);
    }

    {
        // Only known arguments are understood; unknown ones are ignored and
        // a repeated --connections= replaces the earlier value.
        const launch::LaunchArguments parsed = launch::parseLaunchArguments(
            {L"--portable", L"--connections=alpha,beta", L"--unknown=1",
             L"--console-connections=gamma", L"--connections=delta", L"positional"});
        assert(parsed.portable);
        assert(parsed.connectionNames.size() == 1);
        assert(parsed.connectionNames[0] == L"delta");
        assert(parsed.consoleConnectionNames.size() == 1);
        assert(parsed.consoleConnectionNames[0] == L"gamma");

        const launch::LaunchArguments plain = launch::parseLaunchArguments({});
        assert(!plain.portable);
        assert(plain.connectionNames.empty());
        assert(plain.consoleConnectionNames.empty());
    }

    {
        // Forwarded payload round-trips, including names with spaces and a
        // newline (length-prefixed framing), and rejects malformed input.
        launch::LaunchArguments sent;
        sent.portable = true;
        sent.connectionNames = {L"dev box", L"line\nbreak"};
        sent.consoleConnectionNames = {L"console one"};
        launch::LaunchArguments received;
        assert(launch::tryParseForwardedLaunchPayload(
            launch::buildForwardedLaunchPayload(sent), received));
        assert(received.portable);
        assert(received.connectionNames == sent.connectionNames);
        assert(received.consoleConnectionNames == sent.consoleConnectionNames);

        assert(!launch::tryParseForwardedLaunchPayload(L"--connections=alpha", received));
        assert(!launch::tryParseForwardedLaunchPayload(
            L"RDPBOX-FORWARD-1\nportable=2\nregular=0\nconsole=0\n", received));
        assert(!launch::tryParseForwardedLaunchPayload(
            launch::buildForwardedLaunchPayload(sent) + L"junk", received));
        assert(!launch::tryParseForwardedLaunchPayload(
            L"RDPBOX-FORWARD-1\nportable=0\nregular=1\n9999:short\nconsole=0\n", received));
        assert(!launch::tryParseForwardedLaunchPayload(
            L"RDPBOX-FORWARD-1\nportable=0\nregular=257\nconsole=0\n", received));
        assert(!launch::tryParseForwardedLaunchPayload(L"", received));
    }

    {
        launch::LaunchArguments portableLaunch;
        portableLaunch.portable = true;
        portableLaunch.connectionNames = {L"alpha"};
        const launch::ForwardedLaunchPlan mismatch =
            launch::forwardedLaunchPlan(portableLaunch, false);
        assert(mismatch.warnPortableMismatch);
        assert(!mismatch.openConnections);
        const launch::ForwardedLaunchPlan matching =
            launch::forwardedLaunchPlan(portableLaunch, true);
        assert(!matching.warnPortableMismatch);
        assert(matching.openConnections);

        launch::LaunchArguments plainLaunch;
        plainLaunch.connectionNames = {L"alpha"};
        assert(launch::forwardedLaunchPlan(plainLaunch, true).openConnections);
        assert(launch::forwardedLaunchPlan(plainLaunch, false).openConnections);
    }

    {
        // Update relaunch restores console tabs as console tabs.
        const std::wstring params = launch::buildUpdateLaunchParams(
            {{L"alpha", false}, {L"beta", true}, {L"gamma", false}}, true);
        assert(params == L"--portable --connections=\"alpha,gamma\" "
                         L"--console-connections=\"beta\"");
        assert(launch::buildUpdateLaunchParams({}, false).empty());
        assert(launch::buildUpdateLaunchParams({{L"beta", true}}, false)
               == L"--console-connections=\"beta\"");
    }

    return 0;
}
