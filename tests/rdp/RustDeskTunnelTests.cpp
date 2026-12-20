// Lifecycle of the relay tunnel with no network: malformed ids are refused
// before any connection, close() is idempotent, the object can be destroyed
// right after a refused open, and open/close cycles are clean. The rendezvous
// handshake itself is covered by the manual PoC against a live peer.
#include <cassert>
#include <cstdio>

#include "common/rdp/RustDeskTunnel.h"

int main()
{
    // Malformed ids never reach the network.
    for (const wchar_t *bad : { L"", L"12a456789", L"12345 678", L"\t", L"12345678", L"1234567890" }) {
        auto tunnel = rdp::makeRustDeskTunnel();
        std::string error;
        assert(tunnel->open(rdp::RustDeskTunnelSpec{ bad, L"pw" }, error) == 0);
        assert(!error.empty());
        tunnel->close();
        tunnel->close();   // idempotent
    }

    // Destroying right after a refused open must not crash (no detached work).
    {
        auto tunnel = rdp::makeRustDeskTunnel();
        std::string error;
        tunnel->open(rdp::RustDeskTunnelSpec{ L"", L"pw" }, error);
        // no close(): the destructor runs it
    }

    // Repeated open/close cycles on one object.
    {
        auto tunnel = rdp::makeRustDeskTunnel();
        for (int i = 0; i < 3; ++i) {
            std::string error;
            assert(tunnel->open(rdp::RustDeskTunnelSpec{ L"x", L"pw" }, error) == 0);
            tunnel->close();
        }
    }
    std::printf("lifecycle ok\n");
    return 0;
}
