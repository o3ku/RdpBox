#pragma once

#include <algorithm>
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
    // Free-form note shown in the connections list; optional in
    // profiles.json (absent in files written by older versions).
    std::wstring description;
    bool fullScreenOnConnect = false;
    std::string lastConnectedAt;

    // Tried in order after host:port when that fails; each is "host" or "host:port"
    // (port defaults to 3389, IPv6 in brackets: "[::1]:3389"). A leading '#'
    // disables the entry: it is kept (order included) but never connected to.
    // The same marker may prefix host when the first line is disabled.
    std::vector<std::wstring> extraAddresses;

    static Profile create()
    {
        return {};
    }

    // A profile needs a name and at least one enabled (non-'#') address.
    // Inline and self-contained: some test targets link this header's
    // users without ProfileRepository.cpp.
    bool isValid() const
    {
        if (name.empty())
            return false;
        const auto enabled = [](const std::wstring &line) {
            const std::size_t first = line.find_first_not_of(L" \t\r");
            return first != std::wstring::npos && line[first] != L'#';
        };
        if (enabled(host))
            return true;
        return std::any_of(extraAddresses.begin(), extraAddresses.end(), enabled);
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

// Enabled addresses only: host:port followed by extraAddresses, in
// connection order, '#' disabled entries skipped.
std::vector<ProfileAddress> profileAddresses(const Profile &profile);

// The address list as editable lines, one address per line in connection
// order (the first line is host:port, the rest are extraAddresses),
// disabled entries keeping their '#' prefix. The profile dialogs edit
// addresses in this form; a profile without an address yields no lines.
std::vector<std::wstring> profileAddressLines(const Profile &profile);

struct ProfileAddressListParse
{
    // Enabled addresses, in connection order.
    std::vector<ProfileAddress> addresses;
    // Every non-blank line normalized ("host" / "host:port", '#' prefix kept
    // on disabled lines), in line order. This is what gets stored back:
    // first line into host/port, the rest into extraAddresses.
    std::vector<std::wstring> lines;
    // 1-based line number of the first malformed line, 0 when every
    // non-empty line parsed.
    int badLine = 0;
    std::wstring badText;
};

// Parses the editable form back: one address per line, blank lines ignored,
// surrounding whitespace trimmed, a leading '#' disables the line (still
// validated). Stops at the first malformed line.
ProfileAddressListParse parseProfileAddressLines(const std::wstring &text);

// Stores a parse result into a profile, preserving line order and '#'
// disabled markers. No lines clears the address fields.
void applyProfileAddressLines(Profile &profile, const ProfileAddressListParse &parsed);

// First enabled address formatted for display, empty when none is enabled.
std::wstring profileDisplayAddress(const Profile &profile);

// First enabled address plus a " (+N)" suffix when further enabled
// addresses follow (disabled fallbacks do not count), for list display.
std::wstring profileAddressSummary(const Profile &profile);
