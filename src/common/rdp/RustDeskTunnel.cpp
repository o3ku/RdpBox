#include "RustDeskTunnel.h"

namespace rdp
{
namespace
{
// shortcut: relay client not implemented yet; the UI and the connect
// sequence are wired, so this reports the reason instead of pretending.
// Upgrade: speak the hbbr relay protocol (see 4nkitd/rustdesk-cli internal/hbb/relay.go).
class UnavailableTunnel final : public RustDeskTunnel
{
public:
    int open(const RustDeskTunnelSpec &, std::string &errorText) override
    {
        errorText = "RustDesk relay client not implemented yet";
        return 0;
    }
    void close() override {}
};
}

std::unique_ptr<RustDeskTunnel> makeRustDeskTunnel()
{
    return std::make_unique<UnavailableTunnel>();
}
}
