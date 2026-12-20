#pragma once

#include <string>
#include <vector>
struct Profile
{
    std::wstring name;
    std::wstring host;
    int port = 3389;
    std::wstring username;
    std::wstring password;
    std::wstring domain;
    bool clipboardEnabled = true;
    bool ignoreCertificate = true;
    bool fullScreenOnConnect = false;
    std::string lastConnectedAt;

    // Tried in order after host:port when that fails; each is "host" or "host:port"
    // (port defaults to 3389, IPv6 in brackets: "[::1]:3389").
    std::vector<std::wstring> extraAddresses;
    // RustDesk fallback: empty id disables it. Used only after every address failed.
    std::wstring rustdeskId;
    std::wstring rustdeskPassword;

    static Profile create()
    {
        return {};
    }

    bool isValid() const
    {
        return !name.empty() && !host.empty();
    }

};

struct ProfileAddress
{
    std::wstring host;
    int port = 3389;

    bool operator==(const ProfileAddress &) const = default;
};

// Splits "host", "host:port" or "[v6]:port". An empty or malformed input yields an empty host.
ProfileAddress parseProfileAddress(const std::wstring &text);
std::wstring formatProfileAddress(const std::wstring &host, int port);

// host:port followed by extraAddresses, in connection order.
std::vector<ProfileAddress> profileAddresses(const Profile &profile);
