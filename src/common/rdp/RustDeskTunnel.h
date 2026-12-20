#pragma once

#include <memory>
#include <string>

#include "common/NativeTypes.h"

// Opens a loopback TCP port that forwards to the controlled machine's RDP
// service through the RustDesk public relay. Only the relay path is
// implemented: no hole punching. The controlled side keeps running the
// official RustDesk service registered on the public server; this side speaks
// the rendezvous (hbbs), relay (hbbr) and peer handshake itself.
namespace rdp
{
struct RustDeskTunnelSpec
{
    std::wstring id;
    std::wstring password;
    std::wstring token;     // RustDesk account token; read from the local RustDesk config when empty
    // Test hooks, empty in production: the public server and its key are used.
    std::wstring rendezvous;   // hbbs as host:port
    std::wstring serverKey;    // hbbs public key, base64
};

class RustDeskTunnel
{
public:
    virtual ~RustDeskTunnel() = default;

    // Blocks until the loopback listener is accepting or the attempt fails.
    // Returns the loopback port, or 0 with errorText set to a user-facing
    // reason ("RustDesk <id> is offline", "wrong RustDesk password", ...).
    virtual int open(const RustDeskTunnelSpec &spec, std::string &errorText) = 0;

    // Stops forwarding and ends the relay session; safe to call twice.
    virtual void close() = 0;
};

// Production implementation. On Windows it is the relay client
// (RustDeskTunnelWin.cpp); elsewhere a stub that reports the platform.
std::unique_ptr<RustDeskTunnel> makeRustDeskTunnel();
}
