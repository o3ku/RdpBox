#pragma once

#include <memory>
#include <string>

// Opens a loopback TCP port that forwards to the controlled machine's RDP
// service through the RustDesk relay. The relay client speaks only the
// hbbr path (no hole punching): the controlled side keeps running the
// official RustDesk service.
namespace rdp
{
struct RustDeskTunnelSpec
{
    std::wstring id;
    std::wstring password;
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
