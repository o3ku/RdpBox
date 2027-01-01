#pragma once

#include <string>
#include <utility>

// Turns a FreeRDP error string ("ERRCONNECT_LOGON_FAILURE [0x00020014]",
// sometimes with detail appended) into one human sentence for the overlay,
// keeping the original code in parentheses so it stays searchable. Unknown
// errors pass through unchanged. The raw text also lands in the session log.
namespace rdp
{
inline std::string humanizeRdpError(const std::string &errorText)
{
    if (errorText.empty())
        return errorText;

    static constexpr std::pair<const char *, const char *> kKnownErrors[] = {
        { "ERRCONNECT_DNS_NAME_NOT_FOUND",
          "Host name not found - check the address spelling or use an IP" },
        { "ERRCONNECT_DNS_ERROR",
          "DNS lookup failed - check the address and DNS settings" },
        { "ERRCONNECT_CONNECT_TRANSPORT_FAILED",
          "Could not reach the host - off, RDP disabled, firewall, or wrong port" },
        { "ERRCONNECT_CONNECT_FAILED",
          "Connection failed - host unreachable, RDP disabled, or wrong port" },
        { "ERRCONNECT_SECURITY_NEGO_CONNECT_FAILED",
          "Security negotiation failed - the server refused the connection settings" },
        { "ERRCONNECT_TLS_CONNECT_FAILED",
          "TLS handshake failed - the server's security settings are incompatible" },
        { "ERRCONNECT_AUTHENTICATION_FAILED",
          "Authentication failed - check the username and password" },
        { "ERRCONNECT_AUTH_FAILED",
          "Authentication failed - check the username and password" },
        { "ERRCONNECT_LOGON_FAILURE",
          "Logon failed - check the username and password" },
        { "ERRCONNECT_WRONG_PASSWORD",
          "Wrong password" },
        { "ERRCONNECT_PASSWORD_EXPIRED",
          "Password expired - change it on the host first" },
        { "ERRCONNECT_PASSWORD_MUST_CHANGE",
          "Password must be changed - change it on the host first" },
        { "ERRCONNECT_PASSWORD_CERTAINLY_EXPIRED",
          "Password expired - change it on the host first" },
        { "ERRCONNECT_NO_OR_MISSING_CREDENTIALS",
          "No credentials - set a username and password" },
        { "ERRCONNECT_ACCOUNT_LOCKED_OUT",
          "Account locked out - wait for the lockout to end or unlock it" },
        { "ERRCONNECT_ACCOUNT_DISABLED",
          "Account is disabled" },
        { "ERRCONNECT_ACCOUNT_EXPIRED",
          "Account has expired" },
        { "ERRCONNECT_ACCESS_DENIED",
          "Access denied - this account may not log on remotely" },
        { "ERRCONNECT_LOGON_TYPE_NOT_GRANTED",
          "This account is not allowed to log on through Remote Desktop" },
        { "ERRCONNECT_INSUFFICIENT_PRIVILEGES",
          "This account may not log on remotely" },
        { "ERRCONNECT_CERTIFICATE",
          "Server certificate problem" },
        { "ERRCONNECT_ACTIVATION_TIMEOUT",
          "Timed out waiting for the session to start - the host may be busy" },
        { "ERRCONNECT_PRE_CONNECT_FAILED",
          "Connection setup failed before reaching the host" },
        { "ERRCONNECT_POST_CONNECT_FAILED",
          "Connection dropped while the session was starting" },
        { "ERRCONNECT_CONNECT_CANCELLED",
          "Connection cancelled" },
        { "ERRINFO_DISCONNECTED_BY_OTHER_CONNECTION",
          "Another connection took over this session - close the other tab or client (mstsc/console) for this account, then reconnect" },
        { "Another user connected to the server",
          "Another connection took over this session - close the other tab or client (mstsc/console) for this account, then reconnect" },
        { "ERRINFO_RPC_INITIATED_DISCONNECT",
          "Disconnected by the server (another session or an administrator)" },
        { "ERRINFO_RPC_INITIATED_LOGOFF",
          "Logged off by the server" },
        { "ERRINFO_IDLE_TIMEOUT",
          "Disconnected after being idle too long" },
        { "ERRINFO_LOGON_TIMEOUT",
          "Disconnected - logon timed out" },
        { "ERRINFO_DISCONNECTED_BY_USER",
          "Disconnected by the user on the host" },
        { "ERRINFO_LICENSE",
          "Remote Desktop licensing error on the server" },
    };

    for (const auto &[code, human] : kKnownErrors) {
        if (errorText.find(code) != std::string::npos) {
            // Sentence-form keys (FreeRDP sometimes reports the errinfo text
            // without its code) carry no code worth keeping in parentheses.
            if (std::string(code).rfind("ERR", 0) != 0)
                return human;
            return std::string(human) + " (" + code + ")";
        }
    }
    return errorText;
}
}
