#pragma once

#include <cwctype>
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
    // RustDesk fallback: empty id disables it. Used after every address failed,
    // or as the only candidate when the profile has no address at all.
    std::wstring rustdeskId;
    std::wstring rustdeskPassword;

    static Profile create()
    {
        return {};
    }

    // A profile needs a name and something to connect to: an address, a
    // RustDesk id (tunnel-only), or both.
    bool isValid() const
    {
        return !name.empty() && (!host.empty() || !rustdeskId.empty());
    }

};

// Profile-name identity: case-insensitive with C-locale towlower folding,
// the same rule the repository uses for uniqueness. Every lookup by name
// must use this, not a framework's Unicode folding, or names the repository
// allows to coexist (e.g. \u00c4 vs \u00e4) would match each other.
inline bool profileNamesEqual(const std::wstring &left, const std::wstring &right)
{
    if (left.size() != right.size())
        return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (std::towlower(left[i]) != std::towlower(right[i]))
            return false;
    }
    return true;
}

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

// The address list as editable lines, one address per line in connection
// order (the first line is host:port, the rest are extraAddresses). The
// profile dialogs edit addresses in this form; an empty profile (tunnel-only)
// yields no lines.
std::vector<std::wstring> profileAddressLines(const Profile &profile);

struct ProfileAddressListParse
{
    std::vector<ProfileAddress> addresses;
    // 1-based line number of the first malformed line, 0 when every
    // non-empty line parsed.
    int badLine = 0;
    std::wstring badText;
};

// Parses the editable form back: one address per line, blank lines ignored,
// surrounding whitespace trimmed. Stops at the first malformed line.
ProfileAddressListParse parseProfileAddressLines(const std::wstring &text);
