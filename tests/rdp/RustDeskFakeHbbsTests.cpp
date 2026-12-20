// Runs the tunnel's open() against a fake hbbs on loopback, so the rendezvous
// stage (secure_tcp key exchange, punch with the account token, reading the
// answer) is covered without the public server. The fake signs with its own
// key, handed to the tunnel through the spec's test hooks. It answers the
// punch with a refused RelayResponse, so open() fails with that reason after
// having gone through the whole stage. A regression that flips a read
// condition or drops the token fails here.
#include <cassert>
#include <cstdio>
#include <string>
#include <thread>

#include <winsock2.h>
#include <ws2tcpip.h>

#include "common/rdp/RustDeskCrypto.h"
#include "common/rdp/RustDeskProto.h"
#include "common/rdp/RustDeskTunnel.h"

namespace
{
namespace proto = rdp::rustdesk::proto;
namespace crypto = rdp::rustdesk::crypto;
using Bytes = proto::Bytes;

Bytes frame(const Bytes &payload)
{
    const std::uint32_t n = static_cast<std::uint32_t>(payload.size());
    Bytes out;
    if (n <= 0x3f) {
        out.push_back(static_cast<unsigned char>(n << 2));
    } else {
        const std::uint32_t h = (n << 2) | 1;
        out.push_back(static_cast<unsigned char>(h));
        out.push_back(static_cast<unsigned char>(h >> 8));
    }
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

bool sendAll(SOCKET s, const Bytes &data)
{
    std::size_t off = 0;
    while (off < data.size()) {
        const int n = ::send(s, reinterpret_cast<const char *>(data.data() + off), static_cast<int>(data.size() - off), 0);
        if (n <= 0)
            return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

bool recvExact(SOCKET s, unsigned char *p, int len)
{
    int got = 0;
    while (got < len) {
        const int r = ::recv(s, reinterpret_cast<char *>(p + got), len - got, 0);
        if (r <= 0)
            return false;
        got += r;
    }
    return true;
}

bool recvFrame(SOCKET s, Bytes &payload)
{
    unsigned char first = 0;
    if (!recvExact(s, &first, 1))
        return false;
    unsigned char head[4] = { first, 0, 0, 0 };
    const int headLen = (first & 3) + 1;
    if (headLen > 1 && !recvExact(s, head + 1, headLen - 1))
        return false;
    const std::uint32_t n = (static_cast<std::uint32_t>(head[0]) | static_cast<std::uint32_t>(head[1]) << 8
                             | static_cast<std::uint32_t>(head[2]) << 16 | static_cast<std::uint32_t>(head[3]) << 24) >> 2;
    payload.resize(n);
    return n == 0 || recvExact(s, payload.data(), static_cast<int>(n));
}

std::string base64Encode(const Bytes &in)
{
    static const char *chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, bits = 0;
    for (unsigned char c : in) {
        val = (val << 8) | c;
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            out.push_back(chars[(val >> bits) & 63]);
        }
    }
    if (bits > 0)
        out.push_back(chars[(val << (6 - bits)) & 63]);
    while (out.size() % 4)
        out.push_back('=');
    return out;
}

struct Seen
{
    std::string id;
    std::string token;
    bool punch = false;
};

// The server side of secure_tcp, then one punch answered with a refusal.
void serveOne(SOCKET s, Seen &seen, const crypto::Key32 &signSk)
{
    auto kxKp = crypto::generateKeyPair();
    assert(kxKp);
    // KeyExchange{keys:[sig64 || x25519pk32]}
    Bytes toSign(kxKp->publicKey.begin(), kxKp->publicKey.end());
    const Bytes signedBlob = *crypto::sign(toSign, signSk);
    Bytes kx;
    proto::putBytesField(kx, 1, signedBlob);
    sendAll(s, frame(proto::encodeRendezvous(kx, 25)));

    // Client reply: keys = [ephemeral pk, box-sealed session key].
    Bytes reply;
    assert(recvFrame(s, reply));
    Bytes asym, sym;
    proto::Reader rd{ reply.data(), reply.data() + reply.size(), true };
    unsigned f = 0, w = 0;
    while (rd.next(f, w)) {
        if (f != 25 || w != 2) { rd.skip(w); continue; }
        const Bytes sub = rd.bytes();
        proto::Reader r2{ sub.data(), sub.data() + sub.size(), true };
        unsigned f2 = 0, w2 = 0;
        while (r2.next(f2, w2)) {
            if (f2 == 1 && w2 == 2) {
                const Bytes b = r2.bytes();
                (asym.empty() ? asym : sym) = b;
            } else {
                r2.skip(w2);
            }
        }
    }
    assert(asym.size() == 32 && sym.size() == 48);
    crypto::Key32 clientEphemeral{};
    std::copy(asym.begin(), asym.end(), clientEphemeral.begin());
    const auto sessionKeyBytes = crypto::boxOpen(sym, clientEphemeral, kxKp->privateKey);
    assert(sessionKeyBytes && sessionKeyBytes->size() == 32);
    crypto::Key32 sessionKey{};
    std::copy(sessionKeyBytes->begin(), sessionKeyBytes->end(), sessionKey.begin());

    auto seal = [&](const Bytes &plain, std::uint64_t counter) {
        std::array<unsigned char, 24> nonce{};
        for (int i = 0; i < 8; ++i)
            nonce[static_cast<std::size_t>(i)] = static_cast<unsigned char>(counter >> (8 * i));
        return frame(crypto::secretbox(plain, nonce, sessionKey));
    };
    auto open = [&](std::uint64_t counter) {
        Bytes ct;
        assert(recvFrame(s, ct));
        std::array<unsigned char, 24> nonce{};
        for (int i = 0; i < 8; ++i)
            nonce[static_cast<std::size_t>(i)] = static_cast<unsigned char>(counter >> (8 * i));
        auto plain = crypto::secretboxOpen(ct, nonce, sessionKey);
        assert(plain);
        return *plain;
    };

    // The punch: client's first encrypted frame (counter 1). Carries id and token.
    const Bytes punchRaw = open(1);
    const auto punch = proto::decodeRendezvous(punchRaw);
    assert(punch && punch->kind == proto::RendezvousKind::Unknown);   // a request, not a response: not one of the decoded kinds
    proto::Reader pr{ punchRaw.data(), punchRaw.data() + punchRaw.size(), true };
    while (pr.next(f, w)) {
        if (f == 8 && w == 2) {
            const Bytes sub = pr.bytes();
            proto::Reader r2{ sub.data(), sub.data() + sub.size(), true };
            unsigned f2 = 0, w2 = 0;
            while (r2.next(f2, w2)) {
                if (w2 != 2) { r2.skip(w2); continue; }
                const Bytes b = r2.bytes();
                if (f2 == 1) seen.id.assign(b.begin(), b.end());
                if (f2 == 5) seen.token.assign(b.begin(), b.end());
            }
        } else {
            pr.skip(w);
        }
    }
    seen.punch = true;

    // Refuse, server counter 1.
    Bytes rr;
    proto::putStringField(rr, 6, "fake refusal");
    sendAll(s, seal(proto::encodeRendezvous(rr, 19), 1));
}
} // namespace

int main()
{
    WSADATA data{};
    ::WSAStartup(MAKEWORD(2, 2), &data);

    SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
    assert(::bind(listener, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0);
    assert(::listen(listener, 1) == 0);
    int len = sizeof addr;
    ::getsockname(listener, reinterpret_cast<sockaddr *>(&addr), &len);
    const int port = ::ntohs(addr.sin_port);

    // The fake's signing key goes to the tunnel through the hook.
    auto signKp = crypto::signGenerateKeyPair();
    assert(signKp);
    Bytes pub(signKp->first.begin(), signKp->first.end());
    // serveOne signs with its own key; hand that same key in. Re-generate inside the
    // server thread is wrong, so generate here and pass it in.
    Seen seen;
    std::thread server([&] {
        SOCKET s = ::accept(listener, nullptr, nullptr);
        serveOne(s, seen, signKp->second);
        ::closesocket(s);
    });

    rdp::RustDeskTunnelSpec spec;
    spec.id = L"123456789";
    spec.password = L"pw";
    spec.token = L"tok-test";
    spec.rendezvous = L"127.0.0.1:" + std::to_wstring(port);
    const std::string serverKeyB64 = base64Encode(pub);
    spec.serverKey.assign(serverKeyB64.begin(), serverKeyB64.end());
    auto tunnel = rdp::makeRustDeskTunnel();
    std::string error;
    const int tunnelPort = tunnel->open(spec, error);
    tunnel->close();
    server.join();
    ::closesocket(listener);

    // The tunnel went through key exchange and punch, and came back with the
    // server's refusal as the reason.
    assert(tunnelPort == 0);
    assert(error == "fake refusal");
    assert(seen.punch && seen.id == "123456789" && seen.token == "tok-test");
    std::printf("fake hbbs: open() went through secure_tcp and punch (token carried), refusal relayed\n");
    return 0;
}
