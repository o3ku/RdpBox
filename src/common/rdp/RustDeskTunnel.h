#pragma once

#include <memory>
#include <string>

#include "common/NativeTypes.h"

// Opens a loopback TCP port that forwards to the controlled machine's RDP
// service through the RustDesk relay. Only the relay path is implemented: no
// hole punching. The controlled side keeps running the official RustDesk
// service; this side speaks the rendezvous (hbbs), relay (hbbr) and peer
// handshake itself.
namespace rdp
{
struct RustDeskTunnelSpec
{
    std::wstring id;
    std::wstring password;
    std::wstring server;   // "host:port" of hbbs; empty = RustDesk public server
    std::wstring key;      // hbbs public key, base64; empty = public server key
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

// Production implementation (src/common/rdp/RustDeskTunnel.cpp).
std::unique_ptr<RustDeskTunnel> makeRustDeskTunnel();
}
