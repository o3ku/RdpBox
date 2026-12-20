// Manual PoC: opens the relay tunnel against a real hbbs/hbbr and the
// controlled peer, then sends an RDP X.224 Connection Request through it and
// waits for the peer's Confirm. Not a ctest: it needs a live peer.
//   RustDeskTunnelPoc <id> <password> <server host:port> <server key base64>
#include <cstdio>
#include <cstring>
#include <string>

#include <winsock2.h>

#include "common/rdp/RustDeskTunnel.h"

int main(int argc, char **argv)
{
    if (argc < 5) {
        std::fprintf(stderr, "usage: %s <id> <password> <server> <key>\n", argv[0]);
        return 2;
    }
    rdp::RustDeskTunnelSpec spec;
    spec.id.assign(argv[1], argv[1] + std::strlen(argv[1]));
    spec.password.assign(argv[2], argv[2] + std::strlen(argv[2]));
    spec.server.assign(argv[3], argv[3] + std::strlen(argv[3]));
    spec.key.assign(argv[4], argv[4] + std::strlen(argv[4]));

    WSADATA data{};
    ::WSAStartup(MAKEWORD(2, 2), &data);
    auto tunnel = rdp::makeRustDeskTunnel();
    std::string error;
    const int port = tunnel->open(spec, error);
    if (port <= 0) {
        std::printf("TUNNEL FAILED: %s\n", error.c_str());
        return 1;
    }
    std::printf("TUNNEL OK loopback=%d\n", port);

    // Connect to the loopback port and speak the first RDP PDU.
    SOCKET s = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
    addr.sin_port = ::htons(static_cast<u_short>(port));
    if (::connect(s, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == SOCKET_ERROR) {
        std::printf("LOOPBACK CONNECT FAILED wsa=%d\n", WSAGetLastError());
        return 1;
    }
    // X.224 Connection Request: TPKT + RDP_NEG_REQ asking for TLS (protocol 1)
    const unsigned char req[] = {
        0x03, 0x00, 0x00, 0x13, 0x0e, 0xe0, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x08, 0x00, 0x01, 0x00, 0x03, 0x00, 0x00 };
    if (::send(s, reinterpret_cast<const char *>(req), sizeof req, 0) != sizeof req) {
        std::printf("SEND FAILED\n");
        return 1;
    }
    unsigned char buf[64];
    const int n = ::recv(s, reinterpret_cast<char *>(buf), sizeof buf, 0);
    if (n < 11) {
        std::printf("NO RDP ANSWER (recv=%d wsa=%d)\n", n, WSAGetLastError());
        return 1;
    }
    std::printf("RDP ANSWER %d bytes, TPKT len=%u, RDP_NEG_RSP type=0x%02x selected=%u\n",
                n, (buf[2] << 8) | buf[3], buf[11], (buf[15] << 24) | (buf[14] << 16) | (buf[13] << 8) | buf[12]);
    ::closesocket(s);
    tunnel->close();
    return 0;
}
