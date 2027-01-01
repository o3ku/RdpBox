#pragma once

#include <string>
#include <vector>

#include "common/profiles/Profile.h"

// Drives one connection attempt through the profile's addresses, in order.
// Every failure moves to the next candidate; the sequence ends when one
// connects or all have failed. The UI owns the FreeRdpProcess and asks this
// what to start next.
namespace rdp
{
struct ConnectCandidate
{
    std::wstring label;   // what the overlay shows: "host:port"
    std::wstring host;    // what FreeRDP connects to
    int port = 3389;
};

enum class CandidateOutcome
{
    Pending,
    Connecting,
    Failed,
    Connected,
};

// The credentials and options one attempt runs with, snapshotted at reset().
// Editing the profile mid-attempt must not leak new credentials into the
// remaining candidates of the old address list.
struct ConnectAttemptSettings
{
    std::wstring username;
    std::wstring password;
    // Session-level override (tab menu "Open console session"), not a
    // profile field: connect to the console/admin session (mstsc /admin).
    bool consoleSession = false;
};

class ConnectSequence
{
public:
    // Builds the candidate list from the profile; a profile without a valid
    // first address yields an empty sequence.
    void reset(const Profile &profile, bool consoleSession = false);

    const ConnectAttemptSettings &settings() const;

    bool empty() const;
    bool exhausted() const;

    const ConnectCandidate *current() const;   // nullptr once exhausted

    // TCP connect budget for current(): a dead address must not stall the
    // fallback chain, so non-last candidates get a shorter timeout than the
    // last one, which has nothing behind it.
    int currentConnectTimeoutMs() const;

    // The view is about to connect to current(): mark it connecting.
    void markConnecting();
    // current() failed with this error text (may be empty); advances unless the
    // failure is one every other address would hit with the same credentials.
    // Returns true when another candidate remains.
    bool noteFailure(const std::string &errorText);
    // current() connected: the sequence is done until the next reset().
    void noteConnected();


    // Multi-line overlay: one line per candidate, "symbol  label  error", and
    // a trailing hint once every candidate has failed. While a candidate is
    // connecting, elapsedSeconds (>= 0) is shown next to it so a long wait
    // does not look like a hang.
    std::wstring overlayText(int elapsedSeconds = -1) const;

private:
    struct Entry
    {
        ConnectCandidate candidate;
        CandidateOutcome outcome = CandidateOutcome::Pending;
        std::string error;
    };

    ConnectAttemptSettings m_settings;
    std::vector<Entry> m_entries;
    std::size_t m_index = 0;
    // Once a candidate connected the sequence is done for good: a later
    // disconnect is the end of a session, never a reason to try the next
    // address. The views already gate on that, but the sequence itself
    // must not advance either - on a single-session host the next address
    // logging on would force-disconnect the session that just came up.
    bool m_connected = false;
};
}
