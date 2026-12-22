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
    std::wstring domain;
    bool clipboardEnabled = true;
    bool ignoreCertificate = true;
};

class ConnectSequence
{
public:
    // Builds the candidate list from the profile; a profile without a valid
    // first address yields an empty sequence.
    void reset(const Profile &profile);

    const ConnectAttemptSettings &settings() const;

    bool empty() const;
    bool exhausted() const;

    const ConnectCandidate *current() const;   // nullptr once exhausted

    // The view is about to connect to current(): mark it connecting.
    void markConnecting();
    // current() failed with this error text (may be empty); advances unless the
    // failure is one every other address would hit with the same credentials.
    // Returns true when another candidate remains.
    bool noteFailure(const std::string &errorText);
    // current() connected: the sequence is done until the next reset().
    void noteConnected();


    // Multi-line overlay: one line per candidate, "symbol  label  error", and
    // a trailing hint once every candidate has failed.
    std::wstring overlayText() const;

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
};
}
