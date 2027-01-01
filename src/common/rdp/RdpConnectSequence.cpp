#include "RdpConnectSequence.h"

#include "common/rdp/RdpErrorText.h"

#include <algorithm>

namespace rdp
{
namespace
{
std::wstring wideFromUtf8Lossy(const std::string &text)
{
    // FreeRDP error strings are ASCII with the host name in them; a lossy
    // conversion keeps the overlay readable without pulling in Win32 here.
    return std::wstring(text.begin(), text.end());
}

std::wstring trimmedForOverlay(const std::string &error)
{
    std::wstring text = wideFromUtf8Lossy(error);
    // One line per candidate: a newline inside the error would break the list.
    std::replace(text.begin(), text.end(), L'\r', L' ');
    std::replace(text.begin(), text.end(), L'\n', L' ');
    const auto notSpace = [](wchar_t c) { return c != L' ' && c != L'\t'; };
    text.erase(text.begin(), std::find_if(text.begin(), text.end(), notSpace));
    text.erase(std::find_if(text.rbegin(), text.rend(), notSpace).base(), text.end());
    return text;
}
}

void ConnectSequence::reset(const Profile &profile, bool consoleSession)
{
    m_entries.clear();
    m_index = 0;
    m_connected = false;
    m_settings = { profile.username, profile.password, consoleSession };

    for (const ProfileAddress &address : profileAddresses(profile)) {
        ConnectCandidate candidate;
        candidate.label = formatProfileAddress(address.host, address.port);
        candidate.host = address.host;
        candidate.port = address.port;
        m_entries.push_back({ std::move(candidate), CandidateOutcome::Pending, {} });
    }
}

const ConnectAttemptSettings &ConnectSequence::settings() const
{
    return m_settings;
}

bool ConnectSequence::empty() const
{
    return m_entries.empty();
}

bool ConnectSequence::exhausted() const
{
    return m_index >= m_entries.size();
}

const ConnectCandidate *ConnectSequence::current() const
{
    return exhausted() ? nullptr : &m_entries[m_index].candidate;
}

int ConnectSequence::currentConnectTimeoutMs() const
{
    constexpr int kFallbackCandidateTimeoutMs = 8000;
    constexpr int kLastCandidateTimeoutMs = 15000;
    return (m_index + 1 < m_entries.size()) ? kFallbackCandidateTimeoutMs
                                            : kLastCandidateTimeoutMs;
}

void ConnectSequence::markConnecting()
{
    if (!exhausted())
        m_entries[m_index].outcome = CandidateOutcome::Connecting;
}

bool ConnectSequence::noteFailure(const std::string &errorText)
{
    if (exhausted() || m_connected)
        return false;
    m_entries[m_index].outcome = CandidateOutcome::Failed;
    m_entries[m_index].error = errorText;
    ++m_index;
    // The same credentials go to every address, so a refused logon would be
    // refused everywhere; retrying it only risks locking the account.
    // FreeRDP reports it as ERRCONNECT_AUTH_FAILED.
    //
    // A session replaced by another connection ends the sequence too: the
    // host was reached and logged on to, so the next address (often the same
    // host by another name) would only log on again and force-disconnect
    // whichever connection now holds the session - on a single-session host
    // that ping-pongs with the other client instead of falling back.
    if (errorText.find("ERRCONNECT_AUTH_FAILED") != std::string::npos
        || errorText.find("ERRCONNECT_AUTHENTICATION_FAILED") != std::string::npos
        || errorText.find("ERRCONNECT_LOGON_FAILURE") != std::string::npos
        || errorText.find("Logon failed") != std::string::npos
        || errorText.find("ERRINFO_DISCONNECTED_BY_OTHER_CONNECTION") != std::string::npos
        || errorText.find("Another user connected to the server") != std::string::npos)
        m_index = m_entries.size();
    return !exhausted();
}

void ConnectSequence::noteConnected()
{
    if (exhausted())
        return;
    m_connected = true;
    m_entries[m_index].outcome = CandidateOutcome::Connected;
}

std::wstring ConnectSequence::overlayText(int elapsedSeconds) const
{
    std::wstring out;
    for (std::size_t i = 0; i < m_entries.size(); ++i) {
        const Entry &entry = m_entries[i];
        const wchar_t *symbol = L"\x2022"; // pending: bullet
        switch (entry.outcome) {
        case CandidateOutcome::Connecting:
            symbol = L"\x25CB"; // circle
            break;
        case CandidateOutcome::Failed:
            symbol = L"\x2715"; // cross
            break;
        case CandidateOutcome::Connected:
            symbol = L"\x2713"; // check
            break;
        case CandidateOutcome::Pending:
            break;
        }
        out += symbol;
        out += L"  ";
        out += entry.candidate.label;
        if (entry.outcome == CandidateOutcome::Connecting) {
            out += L"  connecting";
            if (elapsedSeconds >= 0) {
                out += L"... ";
                out += std::to_wstring(elapsedSeconds);
                out += L"s";
            }
        } else if (entry.outcome == CandidateOutcome::Failed) {
            const std::wstring error = trimmedForOverlay(humanizeRdpError(entry.error));
            out += L"  ";
            out += error.empty() ? L"failed" : error;
        }
        if (i + 1 < m_entries.size())
            out += L"\r\n";
    }
    if (exhausted() && !m_entries.empty())
        out += L"\r\n\r\nClick anywhere to reconnect\r\nRight-click the tab to edit the connection";
    return out;
}
}
