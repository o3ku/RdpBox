#include "RustDeskTunnel.h"

namespace rdp
{
#ifdef _WIN32
// RustDeskTunnelWin.cpp
std::unique_ptr<RustDeskTunnel> makeRustDeskTunnelForPlatform();

std::unique_ptr<RustDeskTunnel> makeRustDeskTunnel()
{
    return makeRustDeskTunnelForPlatform();
}

#else
namespace
{
// The relay client is WinSock only for now; the connect sequence still
// lists the candidate so the user sees why it was skipped.
// shortcut: no POSIX relay client, upgrade when the Qt build needs the tunnel off Windows.
class UnsupportedTunnel final : public RustDeskTunnel
{
public:
    int open(const RustDeskTunnelSpec &, std::string &errorText) override
    {
        errorText = "RustDesk tunnel is not available on this platform yet";
        return 0;
    }
    void close() override {}
};
}

std::unique_ptr<RustDeskTunnel> makeRustDeskTunnel()
{
    return std::make_unique<UnsupportedTunnel>();
}
#endif
}
