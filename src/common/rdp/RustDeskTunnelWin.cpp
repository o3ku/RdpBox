#include "RustDeskTunnel.h"

#include "common/profiles/Profile.h"
#include "common/rdp/RustDeskCrypto.h"
#include "common/rdp/RustDeskLocalConfig.h"
#include "common/rdp/RustDeskProto.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <map>
#include <mutex>
#include <thread>
#include <cstdio>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <cstdio>
#include <cstdlib>

namespace rdp
{
namespace
{
namespace proto = rustdesk::proto;
namespace crypto = rustdesk::crypto;
using Bytes = proto::Bytes;

struct WsaSession
{
    WsaSession()
    {
        WSADATA data{};
        ::WSAStartup(MAKEWORD(2, 2), &data);
    }
    ~WsaSession() { ::WSACleanup(); }
};

WsaSession &wsaSession()
{
    static WsaSession session;
    return session;
}
constexpr const char *kPublicRendezvous = "rs-ny.rustdesk.com";
constexpr const char *kPublicServerKey = "OeVuKk5nlHiXp+APNn0Y3pC1Iwpwn44JGqrQCsWqmBw=";   // rustdesk/hbb_common config.rs RS_PUB_KEY (public constant)
constexpr int kRendezvousPort = 21116;
constexpr int kRelayPort = 21117;
constexpr int kConnTypePortForward = 2;

constexpr const char *kVersion = "1.5.0";
constexpr int kHandshakeTimeoutMs = 15000;
constexpr std::uint32_t kChannelWindow = 256 * 1024;                     // port_forward_mux.rs CHANNEL_WINDOW
constexpr std::uint64_t kWindowUpdateThreshold = kChannelWindow / 2;     // UPDATE_THRESHOLD

// UTF-8, so a non-ASCII password hashes as the RustDesk client hashes it
// (the wide-to-narrow cast below dropped every char above 0xFF).
std::string narrow(const std::wstring &wide)
{
    if (wide.empty())
        return {};
    const int len = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(len), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

std::wstring widen(const std::string &s)
{
    return std::wstring(s.begin(), s.end());
}

void shutdownSocket(SOCKET s)
{
    if (s != INVALID_SOCKET) {
        ::shutdown(s, SD_BOTH);
        ::closesocket(s);
    }
}

bool waitReadable(SOCKET s, int timeoutMs)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval tv{};
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    const int r = ::select(0, &set, nullptr, nullptr, &tv);
    return r == 1;
}

// Sends every byte or returns false.
bool sendAll(SOCKET s, const Bytes &data)
{
    std::size_t off = 0;
    while (off < data.size()) {
        const int n = ::send(s, reinterpret_cast<const char *>(data.data() + off),
                             static_cast<int>(std::min<std::size_t>(data.size() - off, 1 << 20)), 0);
        if (n <= 0)
            return false;
        off += static_cast<std::size_t>(n);
    }
    return true;
}

bool recvSome(SOCKET s, Bytes &into)
{
    unsigned char buf[16384];
    const int n = ::recv(s, reinterpret_cast<char *>(buf), sizeof buf, 0);
    if (n <= 0)
        return false;
    into.insert(into.end(), buf, buf + n);
    return true;
}

// hbb_common BytesCodec framing: 1-4 byte little-endian length with the
// header size in the low two bits, length << 2.
Bytes encodeFrame(const Bytes &payload)
{
    const std::uint32_t len = static_cast<std::uint32_t>(payload.size());
    Bytes out;
    if (len <= 0x3f) {
        out.push_back(static_cast<unsigned char>(len << 2));
    } else if (len <= 0x3fff) {
        const std::uint32_t h = (len << 2) | 1;
        out.push_back(static_cast<unsigned char>(h));
        out.push_back(static_cast<unsigned char>(h >> 8));
    } else if (len <= 0x3fffff) {
        const std::uint32_t h = (len << 2) | 2;
        out.push_back(static_cast<unsigned char>(h));
        out.push_back(static_cast<unsigned char>(h >> 8));
        out.push_back(static_cast<unsigned char>(h >> 16));
    } else {
        const std::uint32_t h = (len << 2) | 3;
        out.push_back(static_cast<unsigned char>(h));
        out.push_back(static_cast<unsigned char>(h >> 8));
        out.push_back(static_cast<unsigned char>(h >> 16));
        out.push_back(static_cast<unsigned char>(h >> 24));
    }
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

// Pulls one frame out of buf; false when no complete frame is buffered yet.
bool decodeFrame(Bytes &buf, Bytes &frame)
{
    if (buf.empty())
        return false;
    const int headLen = (buf[0] & 3) + 1;
    if (buf.size() < static_cast<std::size_t>(headLen))
        return false;
    std::uint32_t n = 0;
    for (int i = 0; i < headLen; ++i)
        n |= static_cast<std::uint32_t>(buf[static_cast<std::size_t>(i)]) << (8 * i);
    const std::uint32_t payloadLen = n >> 2;
    if (payloadLen > (1u << 26))
        return false;
    const std::size_t total = static_cast<std::size_t>(headLen) + payloadLen;
    if (buf.size() < total)
        return false;
    frame.assign(buf.begin() + headLen, buf.begin() + total);
    buf.erase(buf.begin(), buf.begin() + total);
    return true;
}

// One framed, optionally encrypted, stream. The encryptor is RustDesk's
// tcp::Encrypt: XSalsa20-Poly1305 with a little-endian 64-bit counter in the
// nonce, both directions counting from 1.
class Stream
{
public:
    Stream(SOCKET s, std::atomic<bool> *cancelled)
        : m_socket(s)
        , m_cancelled(cancelled)
    {
    }
    ~Stream() { shutdownSocket(m_socket); }

    // Unblocks a pending read from another thread (close()); the socket is
    // dead afterwards, which is what close() means.
    void abort()
    {
        if (m_cancelled)
            m_cancelled->store(true);
        shutdownSocket(m_socket);
    }
    Stream(const Stream &) = delete;
    Stream &operator=(const Stream &) = delete;

    void setKey(const crypto::Key32 &key) { m_key = key; m_encrypted = true; }
    // After login the relay carries framed-but-not-protobuf bytes: the RDP
    // stream, each chunk secretbox-sealed as one frame. Frame layering stays,
    // payload interpretation does not matter here.
    // Plain byte pipe: no framing, no crypto. The loopback side always is;
    // the relay side becomes one after login (the peer's port_forward data
    // is raw bytes, as the reference client's SetRaw does).
    void setPlain(bool plain) { m_plain = plain; }

    bool write(const Bytes &payload)
    {
        std::lock_guard<std::mutex> lock(m_writeMutex);
        if (m_plain)
            return sendAll(m_socket, payload);
        Bytes body = payload;
        if (m_encrypted) {
            body = crypto::secretbox(payload, nonceFor(++m_sendCount), m_key);
            if (body.empty())
                return false;
        }
        return sendAll(m_socket, encodeFrame(body));
    }

    // Blocks up to the deadline for one complete frame.
    // Waits up to timeoutMs in 200 ms slices so close() is noticed promptly.
    enum class ReadResult { Frame, Timeout, Closed, Cancelled };
    ReadResult read(Bytes &payload, int timeoutMs)
    {
        for (int waited = 0;;) {
            Bytes frame;
            if (decodeFrame(m_buf, frame)) {
                if (m_encrypted) {
                    if (frame.size() <= 1) {
                        payload = frame;
                        return ReadResult::Frame;
                    }
                    auto plain = crypto::secretboxOpen(frame, nonceFor(++m_recvCount), m_key);
                    if (!plain)
                        return ReadResult::Closed;
                    payload = std::move(*plain);
                } else {
                    payload = std::move(frame);
                }
                return ReadResult::Frame;
            }
            if (m_cancelled && m_cancelled->load())
                return ReadResult::Cancelled;
            if (waited >= timeoutMs)
                return ReadResult::Timeout;
            const int slice = std::min(timeoutMs - waited, 200);
            if (waitReadable(m_socket, slice) && !recvSome(m_socket, m_buf))
                return ReadResult::Closed;
            waited += slice;
        }
    }

private:
    static std::array<unsigned char, 24> nonceFor(std::uint64_t counter)
    {
        std::array<unsigned char, 24> n{};
        for (int i = 0; i < 8; ++i)
            n[static_cast<std::size_t>(i)] = static_cast<unsigned char>(counter >> (8 * i));
        return n;
    }

    SOCKET m_socket;
    std::atomic<bool> *m_cancelled;
    bool m_encrypted = false;
    crypto::Key32 m_key{};
    std::uint64_t m_sendCount = 0;
    std::uint64_t m_recvCount = 0;
    std::mutex m_writeMutex;
    bool m_rawPayload = false;
    bool m_plain = false;
    Bytes m_buf;
};

SOCKET dialTcp(const std::string &host, int port, int timeoutMs, std::string &error)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo *result = nullptr;
    if (::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &result) != 0 || !result) {
        error = "cannot resolve " + host;
        return INVALID_SOCKET;
    }
    SOCKET s = ::socket(result->ai_family, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        ::freeaddrinfo(result);
        error = "socket() failed";
        return INVALID_SOCKET;
    }
    // Non-blocking connect with a deadline, then back to blocking.
    u_long nb = 1;
    ::ioctlsocket(s, FIONBIO, &nb);
    int rc = ::connect(s, result->ai_addr, static_cast<int>(result->ai_addrlen));
    ::freeaddrinfo(result);
    if (rc == SOCKET_ERROR && WSAGetLastError() != WSAEWOULDBLOCK) {
        shutdownSocket(s);
        error = "cannot connect to " + host;
        return INVALID_SOCKET;
    }
    fd_set set;
    FD_ZERO(&set);
    FD_SET(s, &set);
    timeval tv{};
    tv.tv_sec = timeoutMs / 1000;
    tv.tv_usec = (timeoutMs % 1000) * 1000;
    if (::select(0, nullptr, &set, nullptr, &tv) != 1) {
        shutdownSocket(s);
        error = "connect to " + host + " timed out";
        return INVALID_SOCKET;
    }
    nb = 0;
    ::ioctlsocket(s, FIONBIO, &nb);
    return s;
}

std::string base64Decode(const std::string &in)
{
    static const std::string chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, bits = 0;
    for (char c : in) {
        if (c == '=')
            break;
        const std::size_t pos = chars.find(c);
        if (pos == std::string::npos)
            continue;
        val = (val << 6) | static_cast<int>(pos);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((val >> bits) & 0xff));
        }
    }
    return out;
}
// The RustDesk client stores the account token as a plain local option in
// %APPDATA%\RustDesk\config\RustDesk_local.toml: access_token = '...'.
std::string readLocalAccessToken()
{
    wchar_t appdata[MAX_PATH] = {};
    if (::GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) == 0)
        return {};
    const std::wstring path = std::wstring(appdata) + L"\\RustDesk\\config\\RustDesk_local.toml";
    std::ifstream in(path.c_str());
    if (!in)
        return {};
    std::string line;
    while (std::getline(in, line)) {
        if (line.rfind("access_token", 0) != 0)
            continue;
        const std::size_t q1 = line.find('\'');
        const std::size_t q2 = line.find('\'', q1 + 1);
        if (q1 != std::string::npos && q2 != std::string::npos)
            return line.substr(q1 + 1, q2 - q1 - 1);
    }
    return {};
}


// Server settings from the local RustDesk client's RustDesk2.toml, so a
// machine already configured for a self-hosted server tunnels through that
// server (and its key) instead of the public one. Missing file or options
// yield empty fields: public-server defaults.
RustDeskLocalConfig readLocalRustDeskConfig()
{
    wchar_t appdata[MAX_PATH] = {};
    if (::GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) == 0)
        return {};
    const std::wstring path = std::wstring(appdata) + L"\\RustDesk\\config\\RustDesk2.toml";
    std::ifstream in(path.c_str());
    if (!in)
        return {};
    const std::string text((std::istreambuf_iterator<char>(in)),
                           std::istreambuf_iterator<char>());
    return parseRustDeskLocalConfig(text);
}

// Splits "host" / "host:port"; a missing or malformed port keeps the default.
void splitHostPort(const std::string &text, std::string &host, int &port)
{
    const std::size_t colon = text.rfind(':');
    if (colon == std::string::npos || colon == 0) {
        host = text;
        return;
    }
    const int parsed = std::atoi(text.c_str() + colon + 1);
    host = text.substr(0, colon);
    if (parsed >= 1 && parsed <= 65535)
        port = parsed;
}

class RelayTunnel final : public RustDeskTunnel
{
public:
    ~RelayTunnel() override { close(); }

    int open(const RustDeskTunnelSpec &spec, std::string &errorText) override
    {
        close();
        wsaSession();
        m_cancelled = std::make_shared<std::atomic<bool>>(false);
        const std::string id = narrow(spec.id);

        // Refuse a malformed ID before touching the network. Shorter or
        // custom IDs from self-hosted servers are fine (isValidRustDeskId).
        if (!isValidRustDeskId(spec.id)) {
            errorText = "RustDesk ID is empty or contains spaces";
            return 0;
        }
        // Explicit spec fields (tests) win; production reads the local
        // RustDesk client's server configuration, public server otherwise.
        const RustDeskLocalConfig localConfig =
            spec.rendezvous.empty() && spec.serverKey.empty() ? readLocalRustDeskConfig()
                                                              : RustDeskLocalConfig{};
        const bool customServer = !spec.rendezvous.empty() || !localConfig.rendezvousServer.empty();
        const std::string serverKeyB64 = !spec.serverKey.empty() ? narrow(spec.serverKey)
            : !localConfig.key.empty()                           ? localConfig.key
                                                                 : kPublicServerKey;
        const std::string serverKeyRaw = base64Decode(serverKeyB64);
        crypto::Key32 serverPk{};
        if (serverKeyRaw.size() != 32) {
            errorText = "RustDesk server key is not 32 bytes";
            return 0;
        }
        std::memcpy(serverPk.data(), serverKeyRaw.data(), 32);

        // ---- hbbs: ask for the peer, force the relay path ----
        std::string error;
        std::string hbbsHost = kPublicRendezvous;
        int hbbsPort = kRendezvousPort;
        if (!spec.rendezvous.empty())
            splitHostPort(narrow(spec.rendezvous), hbbsHost, hbbsPort);
        else if (!localConfig.rendezvousServer.empty())
            splitHostPort(localConfig.rendezvousServer, hbbsHost, hbbsPort);
        SOCKET hbbs = dialTcp(hbbsHost, hbbsPort, kHandshakeTimeoutMs, error);
        if (hbbs == INVALID_SOCKET) {
            errorText = "RustDesk server unreachable: " + error;
            return 0;
        }
        Stream rendezvous(hbbs, m_cancelled.get());

        // ---- secure_tcp: the public server refuses plain punches; it opens
        // with a signed key exchange and expects the session key sealed back.
        // hbbs opens with a signed key exchange, possibly after one or two
        // unsolicited messages (config updates); skip those.
        Bytes kxRaw;
        std::optional<proto::RendezvousMessage> kxMsg;
        for (int attempts = 0; attempts < 4 && !kxMsg; ++attempts) {
            if (rendezvous.read(kxRaw, kHandshakeTimeoutMs) != Stream::ReadResult::Frame) {
                errorText = "RustDesk server sent no key exchange";
                return 0;
            }
            auto msg = proto::decodeRendezvous(kxRaw);
            if (msg && msg->kind == proto::RendezvousKind::KeyExchange)
                kxMsg = std::move(msg);
        }
        if (!kxMsg || kxMsg->keyExchangeSignedPk.size() != 96) {
            errorText = "RustDesk server key exchange was malformed";
            return 0;
        }
        Bytes hbbsPkRaw;
        if (!crypto::verify(kxMsg->keyExchangeSignedPk, serverPk, hbbsPkRaw) || hbbsPkRaw.size() != 32) {
            errorText = "RustDesk server identity not signed";
            return 0;
        }
        crypto::Key32 hbbsPk{};
        std::copy(hbbsPkRaw.begin(), hbbsPkRaw.end(), hbbsPk.begin());
        auto kxPair = crypto::generateKeyPair();
        auto kxKey = crypto::randomKey();
        if (!kxPair || !kxKey) {
            errorText = "cannot generate session keys";
            return 0;
        }
        const Bytes kxKeyBytes(kxKey->begin(), kxKey->end());
        const auto kxSealed = crypto::boxSeal(kxKeyBytes, hbbsPk, kxPair->privateKey);
        if (!kxSealed) {
            errorText = "cannot seal the session key";
            return 0;
        }
        Bytes kxAsym(kxPair->publicKey.begin(), kxPair->publicKey.end());
        if (!rendezvous.write(proto::encodeKeyExchangeReply(kxAsym, *kxSealed))) {
            errorText = "RustDesk server closed the connection";
            return 0;
        }
        rendezvous.setKey(*kxKey);


        // The account token: the public server answers only logged-in clients.
        std::string token = narrow(spec.token);
        if (token.empty())
            token = readLocalAccessToken();
        if (token.empty() && !customServer) {
            errorText = "RustDesk login required: sign in to the RustDesk client once on this machine";
            return 0;
        }

        if (!rendezvous.write(proto::encodeRendezvous(proto::encodePunchHoleRequest(id, true, token), 8))) {
            errorText = "RustDesk server closed the connection";
            return 0;
        }
        proto::RelayResponse relay;
        bool gotRelay = false;
        for (int i = 0; i < 8 && !gotRelay; ++i) {
            Bytes raw;
            if (rendezvous.read(raw, kHandshakeTimeoutMs) != Stream::ReadResult::Frame) {
                errorText = "no answer from RustDesk server";
                return 0;
            }
            const auto msg = proto::decodeRendezvous(raw);
            if (!msg)
                continue;
            if (msg->kind == proto::RendezvousKind::RelayResponse) {
                relay = msg->relayResponse;
                gotRelay = true;
            } else if (msg->kind == proto::RendezvousKind::PunchHoleResponse) {
                const auto &ph = msg->punchHoleResponse;
                if (!ph.otherFailure.empty()) {
                    errorText = ph.otherFailure;
                    return 0;
                }
                if (ph.failure == 2) {
                    errorText = "RustDesk " + id + " is offline";
                    return 0;
                }
                if (ph.failure == 3) {
                    errorText = "RustDesk server key mismatch";
                    return 0;
                }
                if (ph.failure == 0) {
                    errorText = "RustDesk " + id + " not found";
                    return 0;
                }
            }
            // PunchHole / FetchLocalAddr: hole punching we did not ask for; wait for the relay answer.
        }
        if (!gotRelay) {
            errorText = "RustDesk server did not offer a relay";
            return 0;
        }
        if (!relay.refuseReason.empty()) {
            errorText = relay.refuseReason;
            return 0;
        }
        if (relay.uuid.empty()) {
            errorText = "RustDesk server gave no relay session";
            return 0;
        }
        const Bytes signedIdPk = relay.pk;
        if (signedIdPk.size() <= 64) {
            errorText = "RustDesk server did not sign the peer identity";
            return 0;
        }

        // relay.pk is the peer's IdPk signed by the server; the pk inside is
        // the peer's Ed25519 signing key, which signs the SignedId it sends next.
        Bytes idPkRaw0;
        if (!crypto::verify(signedIdPk, serverPk, idPkRaw0)) {
            errorText = "RustDesk server did not sign the peer identity";
            return 0;
        }
        const auto idPk0 = proto::decodeIdPk(idPkRaw0);
        if (!idPk0 || idPk0->id != id || idPk0->pk.size() != 32) {
            errorText = "RustDesk " + id + ": server-signed identity does not match";
            return 0;
        }
        crypto::Key32 peerSignPk{};
        std::copy(idPk0->pk.begin(), idPk0->pk.end(), peerSignPk.begin());

        // ---- hbbr: claim the relay session ----
        std::string relayHost = hbbsHost;
        int relayPort = kRelayPort;
        if (!localConfig.relayServer.empty())
            splitHostPort(localConfig.relayServer, relayHost, relayPort);
        if (!relay.relayServer.empty()) {
            relayPort = kRelayPort;
            splitHostPort(relay.relayServer, relayHost, relayPort);
        }
        SOCKET hbbr = dialTcp(relayHost, relayPort, kHandshakeTimeoutMs, error);
        if (hbbr == INVALID_SOCKET) {
            errorText = "RustDesk relay unreachable: " + error;
            return 0;
        }
        m_relay = std::make_unique<Stream>(hbbr, m_cancelled.get());
        if (!m_relay->write(proto::encodeRendezvous(proto::encodeRequestRelay(id, relay.uuid, kConnTypePortForward), 18))) {
            errorText = "RustDesk relay closed the connection";
            return 0;
        }

        // ---- peer handshake: SignedId, then key exchange ----
        Bytes raw;
        if (m_relay->read(raw, kHandshakeTimeoutMs) != Stream::ReadResult::Frame) {
            errorText = "RustDesk " + id + " did not answer through the relay";
            return 0;
        }
        const proto::PeerMessage first = proto::decodePeerMessage(raw);
        if (first.kind != proto::PeerKind::SignedId) {
            errorText = "unexpected message from RustDesk " + id;
            return 0;
        }
        Bytes idPkRaw;
        if (!crypto::verify(first.signedId.id, peerSignPk, idPkRaw)) {
            errorText = "RustDesk " + id + ": identity not signed by the server";
            return 0;
        }
        const auto idPk = proto::decodeIdPk(idPkRaw);
        if (!idPk || idPk->id != id || idPk->pk.size() != 32) {
            errorText = "RustDesk " + id + ": identity mismatch";
            return 0;
        }
        crypto::Key32 peerPk{};
        std::copy(idPk->pk.begin(), idPk->pk.end(), peerPk.begin());

        auto ephemeral = crypto::generateKeyPair();
        auto sessionKey = crypto::randomKey();
        if (!ephemeral || !sessionKey) {
            errorText = "cannot generate session keys";
            return 0;
        }
        const Bytes sessionKeyBytes(sessionKey->begin(), sessionKey->end());
        const auto sealed = crypto::boxSeal(sessionKeyBytes, peerPk, ephemeral->privateKey);
        if (!sealed) {
            errorText = "cannot seal the session key";
            return 0;
        }
        proto::PublicKey pkMsg;
        pkMsg.asymmetricValue.assign(ephemeral->publicKey.begin(), ephemeral->publicKey.end());
        pkMsg.symmetricValue = *sealed;
        if (!m_relay->write(proto::encodeRendezvous(proto::encodePublicKey(pkMsg), 4))) {
            errorText = "RustDesk relay closed the connection";
            return 0;
        }
        m_relay->setKey(*sessionKey);

        // ---- login: wait for the challenge, answer with the hashed password ----
        proto::Hash challenge;
        bool gotChallenge = false;
        for (int i = 0; i < 16 && !gotChallenge; ++i) {
            if (m_relay->read(raw, kHandshakeTimeoutMs) != Stream::ReadResult::Frame) {
                errorText = "RustDesk " + id + " did not ask for login";
                return 0;
            }
            const proto::PeerMessage msg = proto::decodePeerMessage(raw);
            if (msg.kind == proto::PeerKind::Hash) {
                challenge = msg.hash;
                gotChallenge = true;
            } else if (msg.kind == proto::PeerKind::TestDelay) {
                m_relay->write(proto::encodeRendezvous(msg.raw, 5));
            }
        }
        if (!gotChallenge) {
            errorText = "RustDesk " + id + " sent no login challenge";
            return 0;
        }
        const Bytes salt(challenge.salt.begin(), challenge.salt.end());
        const Bytes pw(spec.password.begin(), spec.password.end());
        const Bytes h1 = crypto::sha256(pw, salt);
        const Bytes chal(challenge.challenge.begin(), challenge.challenge.end());
        const Bytes proof = crypto::sha256(h1, chal);

        const std::string myId = "rdpbox";
        if (!m_relay->write(proto::encodeRendezvous(proto::encodeLoginRequestMultiplex(
                id, proof, myId, "RdpBox", kVersion, "Windows", "127.0.0.1", 3389), 7))) {
            errorText = "RustDesk relay closed the connection";
            return 0;
        }
        for (int i = 0; i < 16; ++i) {
            const Stream::ReadResult rr = m_relay->read(raw, kHandshakeTimeoutMs);
            if (rr != Stream::ReadResult::Frame) {
                errorText = rr == Stream::ReadResult::Timeout
                    ? "RustDesk " + id + " did not answer the login in time"
                    : "RustDesk " + id + " closed the tunnel during login (check \"Allow TCP tunneling\")";
                return 0;
            }
            const proto::PeerMessage msg = proto::decodePeerMessage(raw);
            if (msg.kind == proto::PeerKind::LoginResponse) {
                if (!msg.loginResponse.error.empty()) {
                    errorText = msg.loginResponse.error.find("assword") != std::string::npos
                        ? "wrong RustDesk password"
                        : "RustDesk " + id + ": " + msg.loginResponse.error;
                    return 0;
                }
                m_loginOk = true;
                break;
            }
            if (msg.kind == proto::PeerKind::Misc) {
                // The peer names its reason in Misc.close_reason; without one it
                // is the tunnel permission.
                errorText = "RustDesk " + id + " refused the tunnel (check \"Allow TCP tunneling\")";
                return 0;
            }
            if (msg.kind == proto::PeerKind::TestDelay)
                m_relay->write(proto::encodeRendezvous(msg.raw, 5));
        }
        if (!m_loginOk) {
            errorText = "RustDesk " + id + " did not confirm the login";
            return 0;
        }

        // Port-forward payload is raw bytes from here on: no framing, no crypto,
        // exactly as the reference client's SetRaw() after login.

        // ---- loopback listener; the session is raw bytes from here on ----
        SOCKET listener = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (listener == INVALID_SOCKET) {
            errorText = "cannot open a loopback listener";
            return 0;
        }
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (::bind(listener, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == SOCKET_ERROR
            || ::listen(listener, 1) == SOCKET_ERROR) {
            shutdownSocket(listener);
            errorText = "cannot bind a loopback port";
            return 0;
        }
        int len = sizeof addr;
        ::getsockname(listener, reinterpret_cast<sockaddr *>(&addr), &len);
        m_listener = listener;
        m_port = ntohs(addr.sin_port);
        m_acceptThread = std::thread([this] { acceptLoop(); });
        return m_port;
    }

    void close() override
    {
        if (m_cancelled)
            m_cancelled->store(true);
        // Shutting the listener and the relay first unblocks accept() and the
        // reader; the channel sockets unblock the writers. Then everything is
        // joined in order, and nothing is freed under a running thread.
        if (m_listener != INVALID_SOCKET) {
            shutdownSocket(m_listener);
            m_listener = INVALID_SOCKET;
        }
        if (m_relay)
            m_relay->abort();
        closeAllChannels();
        if (m_acceptThread.joinable())
            m_acceptThread.join();   // joins the relay reader, then closes channels
        {
            std::lock_guard<std::mutex> lock(m_writersMutex);
            for (auto &t : m_writers)
                if (t.joinable())
                    t.join();
            m_writers.clear();
        }
        m_relay.reset();
        m_drained.clear();
        m_port = 0;
        m_loginOk = false;
        m_nextChannelId = 0;
    }

private:
    // The relay carries PortForwardChannel messages; the loopback connection
    // FreeRDP makes becomes the one channel. The listener closes as soon as
    // that connection is in, so the port is reachable only for the moment
    // between the tunnel coming up and FreeRDP connecting.
    void acceptLoop()
    {
        std::thread reader([this] { relayReaderLoop(); });
        if (m_listener != INVALID_SOCKET && !m_cancelled->load()) {
            SOCKET client = ::accept(m_listener, nullptr, nullptr);
            // One shot, whatever came in: stop listening before anything else.
            const SOCKET listener = m_listener;
            m_listener = INVALID_SOCKET;
            shutdownSocket(listener);
            if (client != INVALID_SOCKET) {
                const int one = 1;
                ::setsockopt(client, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char *>(&one), sizeof one);
                const std::int32_t channelId = ++m_nextChannelId;
                {
                    std::lock_guard<std::mutex> lock(m_channelsMutex);
                    m_channels[channelId] = client;
                }
                proto::PortForwardChannel open;
                open.kind = proto::PortForwardChannel::Kind::Open;
                open.channelId = channelId;
                open.host = "127.0.0.1";
                open.port = 3389;
                open.window = kChannelWindow;
                m_relay->write(proto::encodePortForwardChannel(open));
                std::lock_guard<std::mutex> lock(m_writersMutex);
                m_writers.emplace_back([this, client, channelId] { channelWriter(client, channelId); });
            }
        }
        // The session ends when the relay reader does (close(), or the peer went
        // away). Tear the channel down so FreeRDP sees the drop instead of a
        // socket that never answers.
        reader.join();
        m_cancelled->store(true);
        closeAllChannels();
    }

    // relay -> channels
    void relayReaderLoop()
    {
        Bytes raw;
        while (!m_cancelled->load() && m_relay->read(raw, 60000) == Stream::ReadResult::Frame) {
            const proto::PeerMessage msg = proto::decodePeerMessage(raw);
            if (msg.kind == proto::PeerKind::TestDelay) {
                m_relay->write(proto::encodeRendezvous(msg.raw, 5));
                continue;
            }
            if (msg.kind != proto::PeerKind::PortForwardChannel)
                continue;
            const proto::PortForwardChannel &ch = msg.portForwardChannel;
            using Kind = proto::PortForwardChannel::Kind;
            if (ch.kind == Kind::Data) {
                const SOCKET s = socketFor(ch.channelId);
                if (s != INVALID_SOCKET) {
                    sendAll(s, ch.data);
                    std::uint64_t &drained = m_drained[ch.channelId];
                    drained += std::max<std::uint64_t>(ch.data.size(), 64);
                    if (drained >= kWindowUpdateThreshold) {
                        proto::PortForwardChannel wu;
                        wu.kind = Kind::WindowUpdate;
                        wu.channelId = ch.channelId;
                        wu.add = static_cast<std::uint32_t>(drained);
                        m_relay->write(proto::encodePortForwardChannel(wu));
                        drained = 0;
                    }
                }
            } else if (ch.kind == Kind::Close || (ch.kind == Kind::Opened && !ch.success)) {
                closeChannel(ch.channelId);
            }
        }
    }

    // one loopback socket -> relay
    void channelWriter(SOCKET client, std::int32_t channelId)
    {
        Bytes buf(16384);
        for (;;) {
            const int n = ::recv(client, reinterpret_cast<char *>(buf.data()), static_cast<int>(buf.size()), 0);
            if (n <= 0 || (m_cancelled && m_cancelled->load()))
                break;
            proto::PortForwardChannel d;
            d.kind = proto::PortForwardChannel::Kind::Data;
            d.channelId = channelId;
            d.data.assign(buf.begin(), buf.begin() + n);
            if (!m_relay->write(proto::encodePortForwardChannel(d)))
                break;
        }
        proto::PortForwardChannel close;
        close.kind = proto::PortForwardChannel::Kind::Close;
        close.channelId = channelId;
        m_relay->write(proto::encodePortForwardChannel(close));
        closeChannel(channelId);
    }

    SOCKET socketFor(std::int32_t channelId)
    {
        std::lock_guard<std::mutex> lock(m_channelsMutex);
        const auto it = m_channels.find(channelId);
        return it == m_channels.end() ? INVALID_SOCKET : it->second;
    }

    void closeAllChannels()
    {
        std::vector<SOCKET> sockets;
        {
            std::lock_guard<std::mutex> lock(m_channelsMutex);
            for (auto &[id, s] : m_channels)
                sockets.push_back(s);
            m_channels.clear();
        }
        for (SOCKET s : sockets)
            shutdownSocket(s);
    }

    void closeChannel(std::int32_t channelId)
    {
        SOCKET s = INVALID_SOCKET;
        {
            std::lock_guard<std::mutex> lock(m_channelsMutex);
            const auto it = m_channels.find(channelId);
            if (it != m_channels.end()) {
                s = it->second;
                m_channels.erase(it);
            }
        }
        if (s != INVALID_SOCKET)
            shutdownSocket(s);
    }

    std::shared_ptr<std::atomic<bool>> m_cancelled;
    std::unique_ptr<Stream> m_relay;
    SOCKET m_listener = INVALID_SOCKET;
    std::thread m_acceptThread;
    int m_port = 0;
    bool m_loginOk = false;
    std::mutex m_channelsMutex;
    std::map<std::int32_t, SOCKET> m_channels;
    std::map<std::int32_t, std::uint64_t> m_drained;
    std::int32_t m_nextChannelId = 0;
    std::mutex m_writersMutex;
    std::vector<std::thread> m_writers;
};
}

namespace
{
std::unique_ptr<RustDeskTunnel> makeRelayTunnel()
{
    return std::make_unique<RelayTunnel>();
}
}


// Called by makeRustDeskTunnel() in RustDeskTunnel.cpp; Windows build.
std::unique_ptr<RustDeskTunnel> makeRustDeskTunnelForPlatform()
{
    return makeRelayTunnel();
}
}
