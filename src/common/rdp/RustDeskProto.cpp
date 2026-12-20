#include "RustDeskProto.h"

#include <cstring>

namespace rdp::rustdesk::proto
{
namespace
{
inline std::string stringFromBytes(Bytes &&b)
{
    return std::string(b.begin(), b.end());
}

constexpr unsigned kVarint = 0;
constexpr unsigned kLen64 = 2;

// Field numbers, rendezvous.proto
constexpr unsigned kPunchHoleResponse = 11;
constexpr unsigned kRelayResponse = 19;
constexpr unsigned kKeyExchange = 25;

// Field numbers, message.proto (Message wrapper)
constexpr unsigned kFSignedId = 3;
constexpr unsigned kFPublicKey = 4;
constexpr unsigned kFTestDelay = 5;
constexpr unsigned kFLoginRequest = 7;
constexpr unsigned kFLoginResponse = 8;
constexpr unsigned kFHash = 9;
constexpr unsigned kFMisc = 19;
constexpr unsigned kFPortForwardChannel = 33;
}

void putVarint(Bytes &out, std::uint64_t value)
{
    while (value >= 0x80) {
        out.push_back(static_cast<unsigned char>((value & 0x7f) | 0x80));
        value >>= 7;
    }
    out.push_back(static_cast<unsigned char>(value));
}

void putTag(Bytes &out, unsigned field, unsigned wireType)
{
    putVarint(out, (static_cast<std::uint64_t>(field) << 3) | wireType);
}

void putBytesField(Bytes &out, unsigned field, const Bytes &value)
{
    putTag(out, field, kLen64);
    putVarint(out, value.size());
    out.insert(out.end(), value.begin(), value.end());
}

void putBytesField(Bytes &out, unsigned field, const std::string &value)
{
    putTag(out, field, kLen64);
    putVarint(out, value.size());
    out.insert(out.end(), value.begin(), value.end());
}

void putStringField(Bytes &out, unsigned field, const std::string &value)
{
    putBytesField(out, field, value);
}

void putVarintField(Bytes &out, unsigned field, std::uint64_t value)
{
    putTag(out, field, kVarint);
    putVarint(out, value);
}

void putBoolField(Bytes &out, unsigned field, bool value)
{
    putVarintField(out, field, value ? 1 : 0);
}

void putMessageField(Bytes &out, unsigned field, const Bytes &encoded)
{
    putBytesField(out, field, encoded);
}

bool Reader::next(unsigned &field, unsigned &wireType)
{
    if (!ok || atEnd())
        return false;
    const unsigned char *before = p;
    const std::uint64_t tag = varint();
    if (!ok)
        return false;
    field = static_cast<unsigned>(tag >> 3);
    wireType = static_cast<unsigned>(tag & 7);
    if (field == 0 || p == before) {
        ok = false;
        return false;
    }
    return true;
}


std::uint64_t Reader::varint()
{
    std::uint64_t value = 0;
    int shift = 0;
    while (p < end) {
        const unsigned char b = *p++;
        if (shift < 64)
            value |= static_cast<std::uint64_t>(b & 0x7f) << shift;
        if (!(b & 0x80))
            return value;
        shift += 7;
        if (shift > 70) {
            ok = false;
            return 0;
        }
    }
    ok = false;
    return 0;
}

Bytes Reader::bytes()
{
    const std::uint64_t len = varint();
    if (!ok || len > static_cast<std::uint64_t>(end - p)) {
        ok = false;
        return {};
    }
    Bytes out(p, p + len);
    p += len;
    return out;
}

bool Reader::skip(unsigned wireType)
{
    switch (wireType) {
    case kVarint:
        varint();
        return ok;
    case kLen64: {
        bytes();
        return ok;
    }
    case 1:
        if (end - p < 8) {
            ok = false;
            return false;
        }
        p += 8;
        return true;
    case 5:
        if (end - p < 4) {
            ok = false;
            return false;
        }
        p += 4;
        return true;
    default:
        ok = false;
        return false;
    }
}

// ---- rendezvous.proto ----

Bytes encodePunchHoleRequest(const std::string &id, bool forceRelay, const std::string &token)
{
    // Same fields the reference client sends for a forced relay: id, nat_type
    // SYMMETRIC (no hole punching), the account token the public server
    // requires, version. conn_type is left out: hbbs only forwards it.
    Bytes m;
    putStringField(m, 1, id);
    putVarintField(m, 2, 2 /* NatType SYMMETRIC */);
    putStringField(m, 5, token);
    putStringField(m, 6, "1.4.1");
    putBoolField(m, 8, forceRelay);
    return m;
}

std::optional<PunchHoleResponse> decodePunchHoleResponse(const Bytes &in)
{
    PunchHoleResponse r;
    Reader rd{ in.data(), in.data() + in.size(), true };
    unsigned f = 0, w = 0;
    while (rd.next(f, w)) {
        switch (f) {
        case 1:
            r.hasSocketAddr = !rd.bytes().empty();
            break;
        case 2:
            r.pk = rd.bytes();
            break;
        case 3:
            r.failure = static_cast<int>(rd.varint());
            break;
        case 4:
            r.relayServer = stringFromBytes(rd.bytes());
            break;
        case 7:
            r.otherFailure = stringFromBytes(rd.bytes());
            break;
        default:
            rd.skip(w);
            break;
        }
        if (!rd.ok)
            return std::nullopt;
    }
    return r;
}

std::optional<RelayResponse> decodeRelayResponse(const Bytes &in)
{
    RelayResponse r;
    Reader rd{ in.data(), in.data() + in.size(), true };
    unsigned f = 0, w = 0;
    while (rd.next(f, w)) {
        switch (f) {
        case 2:
            r.uuid = stringFromBytes(rd.bytes());
            break;
        case 3:
            r.relayServer = stringFromBytes(rd.bytes());
            break;
        case 5:
            r.pk = rd.bytes();
            break;
        case 6:
            r.refuseReason = stringFromBytes(rd.bytes());
            break;
        default:
            rd.skip(w);
            break;
        }
        if (!rd.ok)
            return std::nullopt;
    }
    return r;
}

Bytes encodeKeyExchangeReply(const Bytes &asymmetricValue, const Bytes &symmetricValue)
{
    Bytes kx;
    putBytesField(kx, 1, asymmetricValue);
    putBytesField(kx, 1, symmetricValue);
    return encodeRendezvous(kx, kKeyExchange);
}

Bytes encodeRequestRelay(const std::string &id, const std::string &uuid, int connType)
{
    Bytes m;
    putStringField(m, 1, id);
    putStringField(m, 2, uuid);
    putVarintField(m, 7, static_cast<std::uint64_t>(connType));
    return m;
}

Bytes encodeRendezvous(const Bytes &field, unsigned fieldNumber)
{
    Bytes out;
    putMessageField(out, fieldNumber, field);
    return out;
}

std::optional<RendezvousMessage> decodeRendezvous(const Bytes &in)
{
    RendezvousMessage msg;
    Reader rd{ in.data(), in.data() + in.size(), true };
    unsigned f = 0, w = 0;
    while (rd.next(f, w)) {
        if (w != kLen64) {
            rd.skip(w);
            continue;
        }
        const Bytes sub = rd.bytes();
        switch (f) {
        case kPunchHoleResponse:
            if (auto r = decodePunchHoleResponse(sub)) {
                msg.kind = RendezvousKind::PunchHoleResponse;
                msg.punchHoleResponse = *r;
            }
            break;
        case kRelayResponse:
            if (auto r = decodeRelayResponse(sub)) {
                msg.kind = RendezvousKind::RelayResponse;
                msg.relayResponse = *r;
            }
            break;
        case kKeyExchange: {
            msg.kind = RendezvousKind::KeyExchange;
            // keys[0] is the server's signed public key; read the repeated bytes field.
            Reader r2{ sub.data(), sub.data() + sub.size(), true };
            unsigned f2 = 0, w2 = 0;
            while (r2.next(f2, w2)) {
                if (f2 == 1 && w2 == kLen64) {
                    msg.keyExchangeSignedPk = r2.bytes();
                    break;
                }
                r2.skip(w2);
            }
            break;
        }
            break;
        default:
            break;
        }
        if (!rd.ok)
            return std::nullopt;
    }
    return msg;
}

// ---- message.proto ----

Bytes encodeIdPk(const std::string &id, const Bytes &pk)
{
    Bytes m;
    putStringField(m, 1, id);
    putBytesField(m, 2, pk);
    return m;
}

std::optional<IdPk> decodeIdPk(const Bytes &in)
{
    IdPk r;
    Reader rd{ in.data(), in.data() + in.size(), true };
    unsigned f = 0, w = 0;
    while (rd.next(f, w)) {
        if (f == 1 && w == kLen64)
            r.id = stringFromBytes(rd.bytes());
        else if (f == 2 && w == kLen64)
            r.pk = rd.bytes();
        else
            rd.skip(w);
        if (!rd.ok)
            return std::nullopt;
    }
    return r;
}

Bytes encodeSignedId(const SignedId &m)
{
    Bytes out;
    putBytesField(out, 1, m.id);
    return out;
}

Bytes encodePublicKey(const PublicKey &m)
{
    Bytes out;
    putBytesField(out, 1, m.asymmetricValue);
    putBytesField(out, 2, m.symmetricValue);
    return out;
}

Bytes encodeLoginRequest(const std::string &username, const Bytes &password,
                         const std::string &myId, const std::string &myName,
                         const std::string &version, const std::string &platform,
                         const std::string &forwardHost, int forwardPort)
{
    Bytes forward;
    putStringField(forward, 1, forwardHost);
    putVarintField(forward, 2, static_cast<std::uint64_t>(static_cast<std::uint32_t>(forwardPort)));

    Bytes m;
    putStringField(m, 1, username);
    putBytesField(m, 2, password);
    putStringField(m, 4, myId);
    putStringField(m, 5, myName);
    putMessageField(m, 8, forward);
    putStringField(m, 11, version);
    putStringField(m, 13, platform);
    return m;
}

Bytes encodeEmptyPeerMessage()
{
    return {};
}

PeerMessage decodePeerMessage(const Bytes &in)
{
    PeerMessage msg;
    Reader rd{ in.data(), in.data() + in.size(), true };
    unsigned f = 0, w = 0;
    while (rd.next(f, w)) {
        if (w != kLen64) {
            rd.skip(w);
            continue;
        }
        const Bytes sub = rd.bytes();
        switch (f) {
        case kFSignedId:
            msg.kind = PeerKind::SignedId;
            msg.signedId.id = sub.empty() ? Bytes{} : [&] {
                Reader r2{ sub.data(), sub.data() + sub.size(), true };
                unsigned f2 = 0, w2 = 0;
                while (r2.next(f2, w2)) {
                    if (f2 == 1 && w2 == kLen64)
                        return r2.bytes();
                    r2.skip(w2);
                }
                return Bytes{};
            }();
            break;
        case kFPublicKey: {
            msg.kind = PeerKind::PublicKey;
            Reader r2{ sub.data(), sub.data() + sub.size(), true };
            unsigned f2 = 0, w2 = 0;
            while (r2.next(f2, w2)) {
                if (f2 == 1 && w2 == kLen64)
                    msg.publicKey.asymmetricValue = r2.bytes();
                else if (f2 == 2 && w2 == kLen64)
                    msg.publicKey.symmetricValue = r2.bytes();
                else
                    r2.skip(w2);
                if (!r2.ok)
                    break;
            }
            break;
        }
        case kFHash: {
            msg.kind = PeerKind::Hash;
            Reader r2{ sub.data(), sub.data() + sub.size(), true };
            unsigned f2 = 0, w2 = 0;
            while (r2.next(f2, w2)) {
                if (f2 == 1 && w2 == kLen64)
                    msg.hash.salt = stringFromBytes(r2.bytes());
                else if (f2 == 2 && w2 == kLen64)
                    msg.hash.challenge = stringFromBytes(r2.bytes());
                else
                    r2.skip(w2);
                if (!r2.ok)
                    break;
            }
            break;
        }
        case kFLoginResponse: {
            msg.kind = PeerKind::LoginResponse;
            Reader r2{ sub.data(), sub.data() + sub.size(), true };
            unsigned f2 = 0, w2 = 0;
            while (r2.next(f2, w2)) {
                if (f2 == 1 && w2 == kLen64) {
                    const Bytes e = r2.bytes();
                    msg.loginResponse.error = std::string(e.begin(), e.end());
                } else {
                    r2.skip(w2);
                }
                if (!r2.ok)
                    break;
            }
            break;
        }
        case kFTestDelay:
            msg.kind = PeerKind::TestDelay;
            msg.raw = sub;
            break;
        case kFMisc:
            msg.kind = PeerKind::Misc;
            break;
        case kFPortForwardChannel:
            msg.kind = PeerKind::PortForwardChannel;
            msg.portForwardChannel = decodePortForwardChannel(sub);
            break;
            break;
        case kFLoginRequest:
            msg.kind = PeerKind::LoginRequest;
            break;
        default:
            break;
        }
        if (!rd.ok)
            break;
    }
    return msg;
}


PortForwardChannel decodePortForwardChannel(const Bytes &in)
{
    PortForwardChannel m;
    Reader rd{ in.data(), in.data() + in.size(), true };
    unsigned f = 0, w = 0;
    while (rd.next(f, w)) {
        if (w != kLen64) { rd.skip(w); continue; }
        const Bytes sub = rd.bytes();
        Reader r2{ sub.data(), sub.data() + sub.size(), true };
        unsigned f2 = 0, w2 = 0;
        switch (f) {
        case 1:
            m.kind = PortForwardChannel::Kind::Open;
            while (r2.next(f2, w2)) {
                if (w2 == 0) { const auto v = r2.varint(); if (f2 == 1) m.channelId = static_cast<std::int32_t>(v); else if (f2 == 3) m.port = static_cast<std::int32_t>(v); else if (f2 == 4) m.window = static_cast<std::uint32_t>(v); }
                else { const Bytes b = r2.bytes(); if (f2 == 2) m.host.assign(b.begin(), b.end()); }
            }
            break;
        case 2:
            m.kind = PortForwardChannel::Kind::Opened;
            while (r2.next(f2, w2)) {
                if (w2 == 0) { const auto v = r2.varint(); if (f2 == 1) m.channelId = static_cast<std::int32_t>(v); else if (f2 == 2) m.success = v != 0; else if (f2 == 4) m.window = static_cast<std::uint32_t>(v); }
                else { const Bytes b = r2.bytes(); if (f2 == 3) m.message.assign(b.begin(), b.end()); }
            }
            break;
        case 3:
            m.kind = PortForwardChannel::Kind::Data;
            while (r2.next(f2, w2)) {
                if (w2 == 0) { if (f2 == 1) m.channelId = static_cast<std::int32_t>(r2.varint()); }
                else if (f2 == 2) m.data = r2.bytes();
                else r2.skip(w2);
            }
            break;
        case 4:
            m.kind = PortForwardChannel::Kind::Close;
            while (r2.next(f2, w2)) { if (w2 == 0 && f2 == 1) m.channelId = static_cast<std::int32_t>(r2.varint()); else r2.skip(w2); }
            break;
        case 5:
            m.kind = PortForwardChannel::Kind::WindowUpdate;
            while (r2.next(f2, w2)) {
                if (w2 == 0) { const auto v = r2.varint(); if (f2 == 1) m.channelId = static_cast<std::int32_t>(v); else if (f2 == 2) m.add = static_cast<std::uint32_t>(v); }
                else r2.skip(w2);
            }
            break;
        default:
            break;
        }
    }
    return m;
}

Bytes encodePortForwardChannel(const PortForwardChannel &m)
{
    Bytes sub;
    switch (m.kind) {
    case PortForwardChannel::Kind::Open: {
        putVarintField(sub, 1, static_cast<std::uint32_t>(m.channelId));
        putStringField(sub, 2, m.host);
        putVarintField(sub, 3, static_cast<std::uint32_t>(m.port));
        putVarintField(sub, 4, m.window);
        Bytes out; putMessageField(out, 1, sub); return encodeRendezvous(out, kFPortForwardChannel);
    }
    case PortForwardChannel::Kind::Data: {
        putVarintField(sub, 1, static_cast<std::uint32_t>(m.channelId));
        putBytesField(sub, 2, m.data);
        Bytes out; putMessageField(out, 3, sub); return encodeRendezvous(out, kFPortForwardChannel);
    }
    case PortForwardChannel::Kind::Close: {
        putVarintField(sub, 1, static_cast<std::uint32_t>(m.channelId));
        Bytes out; putMessageField(out, 4, sub); return encodeRendezvous(out, kFPortForwardChannel);
    }
    case PortForwardChannel::Kind::WindowUpdate: {
        putVarintField(sub, 1, static_cast<std::uint32_t>(m.channelId));
        putVarintField(sub, 2, m.add);
        Bytes out; putMessageField(out, 5, sub); return encodeRendezvous(out, kFPortForwardChannel);
    }
    default:
        return {};
    }
}

Bytes encodeLoginRequestMultiplex(const std::string &username, const Bytes &password,
                                  const std::string &myId, const std::string &myName,
                                  const std::string &version, const std::string &platform,
                                  const std::string &forwardHost, int forwardPort)
{
    Bytes forward;
    putStringField(forward, 1, forwardHost);
    putVarintField(forward, 2, static_cast<std::uint64_t>(static_cast<std::uint32_t>(forwardPort)));
    putBoolField(forward, 3, true);   // multiplex

    Bytes m;
    putStringField(m, 1, username);
    putBytesField(m, 2, password);
    putStringField(m, 4, myId);
    putStringField(m, 5, myName);
    putMessageField(m, 8, forward);
    putStringField(m, 11, version);
    putStringField(m, 13, platform);
    return m;
}
}

