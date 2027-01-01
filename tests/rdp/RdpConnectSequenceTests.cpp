#include <cassert>
#include <string>

#include "common/profiles/Profile.h"
#include "common/rdp/RdpConnectSequence.h"

int main()
{
    using rdp::CandidateOutcome;
    using rdp::ConnectSequence;

    // A profile with two extra addresses yields three candidates, in order.
    Profile profile = Profile::create();
    profile.name = L"pc";
    profile.host = L"10.0.0.8";
    profile.port = 3390;
    profile.extraAddresses = { L"pc.example.com", L"192.168.1.20" };

    profile.username = L"alice";
    profile.password = L"secret";

    ConnectSequence seq;
    seq.reset(profile);
    // The attempt runs on the settings snapshotted at reset: editing the
    // profile afterwards must not leak new credentials into this attempt.
    profile.username = L"bob";
    profile.password = L"changed";
    assert(seq.settings().username == L"alice");
    assert(seq.settings().password == L"secret");
    assert(!seq.settings().consoleSession);

    // Console is a session-level override snapshotted with the attempt:
    // every fallback candidate of this sequence carries it.
    ConnectSequence consoleSeq;
    consoleSeq.reset(profile, true);
    assert(consoleSeq.settings().consoleSession);
    assert(consoleSeq.current()->host == L"10.0.0.8");
    assert(!seq.empty() && !seq.exhausted());
    assert(seq.current()->label == L"10.0.0.8:3390");
    assert(seq.current()->host == L"10.0.0.8" && seq.current()->port == 3390);

    // The overlay lists every candidate, the current one as connecting, and no hint yet.
    // Non-last candidates get the shorter TCP connect budget.
    assert(seq.currentConnectTimeoutMs() == 8000);
    seq.markConnecting();
    std::wstring text = seq.overlayText();
    assert(text.find(L"\x25CB  10.0.0.8:3390  connecting") != std::wstring::npos);
    // With an elapsed readout the wait is visible, not hang-like.
    assert(seq.overlayText(7).find(L"connecting... 7s") != std::wstring::npos);
    assert(seq.overlayText(0).find(L"connecting... 0s") != std::wstring::npos);
    assert(text.find(L"\x2022  pc.example.com") != std::wstring::npos);
    assert(text.find(L"\x2022  192.168.1.20") != std::wstring::npos);
    assert(text.find(L"reconnect") == std::wstring::npos);

    // Failure advances and keeps the error on that candidate's line.
    // A transport failure advances and keeps the error on that candidate's line.
    assert(seq.noteFailure("ERRCONNECT_CONNECT_FAILED: no route to host"));
    assert(seq.current()->label == L"pc.example.com");
    text = seq.overlayText();
    assert(text.find(L"\x2715  10.0.0.8:3390  Connection failed") != std::wstring::npos);
    assert(text.find(L"(ERRCONNECT_CONNECT_FAILED)") != std::wstring::npos);
    assert(seq.current()->label == L"pc.example.com");
    text = seq.overlayText();
    assert(text.find(L"\x25CB") == std::wstring::npos); // nothing marked connecting until asked

    // Every failure moves on, including an empty error text.
    assert(seq.noteFailure(""));
    text = seq.overlayText();
    assert(text.find(L"\x2715  pc.example.com  failed") != std::wstring::npos);
    assert(!seq.exhausted());
    assert(seq.current()->label == L"192.168.1.20");
    assert(seq.current()->host == L"192.168.1.20" && seq.current()->port == 3389);
    assert(seq.currentConnectTimeoutMs() == 15000); // last candidate: full budget

    seq.markConnecting();
    text = seq.overlayText();
    assert(text.find(L"\x25CB  192.168.1.20  connecting") != std::wstring::npos);

    // Connected: the sequence stays on this candidate and shows the check.
    seq.noteConnected();
    assert(!seq.exhausted());
    text = seq.overlayText();
    assert(text.find(L"\x2713  192.168.1.20") != std::wstring::npos);
    assert(text.find(L"reconnect") == std::wstring::npos);

    // A fresh reset: the hint appears only once all candidates failed.
    ConnectSequence failing;
    failing.reset(profile);
    while (!failing.exhausted()) {
        failing.markConnecting();
        failing.noteFailure("x\ny");
    }
    assert(failing.current() == nullptr);
    text = failing.overlayText();
    assert(text.find(L"\x2715  10.0.0.8:3390  x y") != std::wstring::npos);
    assert(text.find(L"Click anywhere to reconnect") != std::wstring::npos);
    assert(text.find(L"Right-click the tab to edit the connection") != std::wstring::npos);


    // A refused logon ends the sequence: the same credentials go to every
    // address, so retrying them only risks a lockout.
    {
        ConnectSequence auth;
        auth.reset(profile);
        auth.markConnecting();
        assert(!auth.noteFailure("ERRCONNECT_AUTH_FAILED: Logon failed."));
        assert(auth.exhausted());
        const std::wstring t = auth.overlayText();
        assert(t.find(L"\x2715  10.0.0.8:3390  Authentication failed") != std::wstring::npos);
        assert(t.find(L"\x2022  pc.example.com") != std::wstring::npos);   // never tried
        assert(t.find(L"reconnect") != std::wstring::npos);
    }
    // Replaced by another connection ends the sequence: the host was
    // reached, and the next address would only log on again and
    // force-disconnect whoever now holds the single session.
    {
        ConnectSequence replaced;
        replaced.reset(profile);
        replaced.markConnecting();
        assert(!replaced.noteFailure(
            "Another user connected to the server, forcing the disconnection "
            "of the current connection."));
        assert(replaced.exhausted());
        const std::wstring t = replaced.overlayText();
        assert(t.find(L"Another connection took over") != std::wstring::npos);
        assert(t.find(L"\x2022  pc.example.com") != std::wstring::npos);   // never tried
    }
    // Connected on the first address, then disconnected by another
    // connection: the sequence must not fall back to the next address.
    // That next logon would force-disconnect whoever holds the session
    // now (on a single-session host, possibly this session itself).
    {
        ConnectSequence cameUp;
        cameUp.reset(profile);
        cameUp.markConnecting();
        cameUp.noteConnected();
        assert(!cameUp.noteFailure(
            "Another user connected to the server, forcing the disconnection "
            "of the current connection."));
        assert(!cameUp.exhausted());
        assert(cameUp.current()->host == L"10.0.0.8");   // never advanced
        const std::wstring t = cameUp.overlayText();
        assert(t.find(L"\x2713  10.0.0.8:3390") != std::wstring::npos);
        assert(t.find(L"\x2715") == std::wstring::npos);
    }
    // One address: one candidate. No valid host: nothing to try.
    Profile plain = Profile::create();
    plain.name = L"plain";
    plain.host = L"10.0.0.9";
    ConnectSequence single;
    single.reset(plain);
    assert(single.noteFailure("a") == false);
    assert(single.exhausted());

    ConnectSequence invalid;
    invalid.reset(Profile::create());
    assert(invalid.empty() && invalid.exhausted() && invalid.current() == nullptr);
    assert(!invalid.noteFailure("a"));

    // A legacy address-less profile (kept on load for editing) has nothing
    // to connect to: an empty sequence, not a crash.
    Profile noAddress = Profile::create();
    noAddress.name = L"legacy";
    assert(!noAddress.isValid());
    ConnectSequence none;
    none.reset(noAddress);
    assert(none.empty() && none.exhausted() && none.current() == nullptr);
    return 0;
}
