#include <cassert>
#include <string>

#include "common/profiles/Profile.h"
#include "common/rdp/RdpConnectSequence.h"

int main()
{
    using rdp::CandidateOutcome;
    using rdp::ConnectSequence;

    // A profile with two extra addresses and a RustDesk id yields four candidates, in order.
    Profile profile = Profile::create();
    profile.name = L"pc";
    profile.host = L"10.0.0.8";
    profile.port = 3390;
    profile.extraAddresses = { L"pc.example.com", L"192.168.1.20" };
    profile.rustdeskId = L"123456789";

    profile.username = L"alice";
    profile.password = L"secret";
    profile.rustdeskPassword = L"tunnel-secret";

    ConnectSequence seq;
    seq.reset(profile);
    // The attempt runs on the settings snapshotted at reset: editing the
    // profile afterwards must not leak new credentials into this attempt.
    profile.username = L"bob";
    profile.password = L"changed";
    assert(seq.settings().username == L"alice");
    assert(seq.settings().password == L"secret");
    assert(seq.settings().rustdeskId == L"123456789");
    assert(seq.settings().rustdeskPassword == L"tunnel-secret");
    assert(!seq.empty() && !seq.exhausted());
    assert(seq.current()->label == L"10.0.0.8:3390");
    assert(seq.current()->host == L"10.0.0.8" && seq.current()->port == 3390);
    assert(!seq.currentIsTunnel());

    // The overlay lists every candidate, the current one as connecting, and no hint yet.
    seq.markConnecting();
    std::wstring text = seq.overlayText();
    assert(text.find(L"\x25CB  10.0.0.8:3390  connecting") != std::wstring::npos);
    assert(text.find(L"\x2022  pc.example.com") != std::wstring::npos);
    assert(text.find(L"\x2022  RustDesk 123456789") != std::wstring::npos);
    assert(text.find(L"reconnect") == std::wstring::npos);

    // Failure advances and keeps the error on that candidate's line.
    // A transport failure advances and keeps the error on that candidate's line.
    assert(seq.noteFailure("ERRCONNECT_CONNECT_FAILED: no route to host"));
    assert(seq.current()->label == L"pc.example.com");
    text = seq.overlayText();
    assert(text.find(L"\x2715  10.0.0.8:3390  ERRCONNECT_CONNECT_FAILED: no route to host") != std::wstring::npos);
    assert(seq.current()->label == L"pc.example.com");
    text = seq.overlayText();
    assert(text.find(L"\x25CB") == std::wstring::npos); // nothing marked connecting until asked

    // Every failure moves on, including an empty error text.
    assert(seq.noteFailure(""));
    text = seq.overlayText();
    assert(text.find(L"\x2715  pc.example.com  failed") != std::wstring::npos);
    assert(seq.noteFailure("timeout"));
    assert(!seq.exhausted());
    assert(seq.currentIsTunnel());
    assert(seq.current()->label == L"RustDesk 123456789");

    // An error with a newline is flattened onto one line.
    seq.markConnecting();
    text = seq.overlayText();
    assert(text.find(L"\x25CB  RustDesk 123456789  opening tunnel") != std::wstring::npos);

    // Resolving the tunnel turns the candidate into a loopback address for FreeRDP.
    seq.resolveTunnel(13389);
    assert(!seq.currentIsTunnel());
    assert(seq.current()->host == L"127.0.0.1" && seq.current()->port == 13389);

    // Connected: the sequence stays on this candidate and shows the check.
    seq.noteConnected();
    assert(!seq.exhausted());
    text = seq.overlayText();
    assert(text.find(L"\x2713  RustDesk 123456789") != std::wstring::npos);
    assert(text.find(L"reconnect") == std::wstring::npos);

    // A fresh reset after the tunnel failed: the hint appears only once all failed.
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
        assert(t.find(L"\x2715  10.0.0.8:3390  ERRCONNECT_AUTH_FAILED: Logon failed.") != std::wstring::npos);
        assert(t.find(L"\x2022  pc.example.com") != std::wstring::npos);   // never tried
        assert(t.find(L"reconnect") != std::wstring::npos);
    }
    // No RustDesk id: no tunnel candidate. No valid host: nothing to try.
    Profile plain = Profile::create();
    plain.name = L"plain";
    plain.host = L"10.0.0.9";
    ConnectSequence noTunnel;
    noTunnel.reset(plain);
    assert(noTunnel.noteFailure("a") == false);
    assert(noTunnel.exhausted());

    ConnectSequence invalid;
    invalid.reset(Profile::create());
    assert(invalid.empty() && invalid.exhausted() && invalid.current() == nullptr);
    assert(!invalid.noteFailure("a"));

    // Tunnel-only profile: no address, just a RustDesk id. The tunnel is the
    // one candidate.
    Profile tunnelOnly = Profile::create();
    tunnelOnly.name = L"tunnel";
    tunnelOnly.rustdeskId = L"123456789";
    assert(tunnelOnly.isValid());
    ConnectSequence tunnel;
    tunnel.reset(tunnelOnly);
    assert(!tunnel.empty() && !tunnel.exhausted());
    assert(tunnel.currentIsTunnel());
    assert(tunnel.current()->label == L"RustDesk 123456789");
    tunnel.markConnecting();
    assert(tunnel.overlayText().find(L"opening tunnel") != std::wstring::npos);
    assert(!tunnel.noteFailure("relay refused"));
    assert(tunnel.exhausted());
    return 0;
}
