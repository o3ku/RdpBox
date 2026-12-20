// Vectors generated with PyNaCl 1.5.0 (libsodium) by gen_crypto_vectors.py:
// the OpenSSL-built primitives must be byte-identical to NaCl's.
#include <cassert>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>

#include "common/rdp/RustDeskCrypto.h"
#include "common/rdp/RustDeskProto.h"

using namespace rdp::rustdesk;
using rdp::rustdesk::proto::Bytes;

namespace
{
Bytes unhex(const char *hex)
{
    Bytes out;
    for (size_t i = 0; hex[i] && hex[i + 1]; i += 2) {
        unsigned v = 0;
        sscanf(hex + i, "%2x", &v);
        out.push_back(static_cast<unsigned char>(v));
    }
    return out;
}

std::string hex(const Bytes &b)
{
    std::string out;
    char buf[4];
    for (unsigned char c : b) {
        snprintf(buf, sizeof buf, "%02x", c);
        out += buf;
    }
    return out;
}

crypto::Key32 key32(const char *hex)
{
    crypto::Key32 k{};
    const Bytes b = unhex(hex);
    assert(b.size() == 32);
    std::copy(b.begin(), b.end(), k.begin());
    return k;
}
}

int main()
{
    const Bytes pt = unhex("526470426f782074756e6e656c207465737420766563746f723a2068656c6c6f2072656c6179");

    // ---- secretbox: fixed key = 00..1f, nonce = 00..17 ----
    {

        crypto::Key32 key{};
        for (int i = 0; i < 32; ++i)
            key[static_cast<size_t>(i)] = static_cast<unsigned char>(i);
        std::array<unsigned char, 24> nonce{};
        for (int i = 0; i < 24; ++i)
            nonce[static_cast<size_t>(i)] = static_cast<unsigned char>(i);

// Stage vectors from golang.org/x/crypto (what rustdesk-cli links).
{
std::array<unsigned char, 16> in16{};
for (int i = 0; i < 16; ++i)
in16[static_cast<size_t>(i)] = static_cast<unsigned char>(i);
const crypto::Key32 sub = crypto::detail::hsalsa20(key, in16.data());
assert(hex(Bytes(sub.begin(), sub.end())) == "f2a52d7cea2bb6babc32b07f89e22487a063c2481084ff41b8190fb7839d501c");
unsigned char n8[8];
for (int i = 0; i < 8; ++i)
n8[i] = static_cast<unsigned char>(16 + i);
unsigned char blk[64];
crypto::detail::salsa20Block(blk, sub, n8, 0);
assert(hex(Bytes(blk, blk + 64)) == "7cb660afdd9ec6468f57dd6d2433f93428fd82cd7386c5471a24d8ad2a525b6e5eff384fc7caa210bb3c8f3e688f4a9752a546df8c253fef17a2679455c7a1e1");
crypto::detail::salsa20Block(blk, sub, n8, 1);
assert(hex(Bytes(blk, blk + 64)) == "83dbf5d545b0f502b98de0997a66ab432341689ff397dc4fbc1f27bd1a6197f5dc80ff190516c9ed14f281d1ca738882f6d3d2fb921e2ef899389e0a223be7ae");
}

        const Bytes ct = crypto::secretbox(pt, nonce, key);
        assert(hex(ct) == "3608d0b525198f19a4ffc6305ca52a050c9b480da8b28264ce52e15b04af3ef221d166a9e9464b80659847fc30abcd8ea3a990b924c9");
        auto back = crypto::secretboxOpen(ct, nonce, key);
        assert(back && *back == pt);
        // Any bit flip must fail the tag check.
        Bytes tampered = ct;
        tampered[20] ^= 1;
        assert(!crypto::secretboxOpen(tampered, nonce, key).has_value());

    }


    // ---- box (crypto_box, zero nonce) ----
    {
        const crypto::Key32 theirPk = key32("eba554ea8afa2462c464f05d9e25aa8bea49ae4b51730269dc63ab9afafd393d");
        const crypto::Key32 ourSk = key32("65472d6006d8e67e5ba795dd2488d95cbd7a0969fcd74fe94492302ca14b171b");
        const crypto::Key32 ourPk = key32("be5eba4f85b80c7e2133db2e69bcc0f8a3b77bca35a5ba2ec45f4e487917c703");
        const crypto::Key32 theirSk = key32("5d5eb2e3c9c59533961813a4c3051c54047337e7dd83baaad5a815d04f4c5843");
        const Bytes expected = unhex("b6a6dc16dcd12e4c47a0a041d19055d7c248f4f15ee85b1ee714a500a5b73049f46b4d28c241b7fc93a771f7f2f830b96e4f7c2a4bc0");
        const auto sealed = crypto::boxSeal(pt, theirPk, ourSk);
        assert(sealed && *sealed == expected);
        // The peer opens with its own private key and our public key.
        const auto opened = crypto::boxOpen(*sealed, ourPk, theirSk);
        assert(opened && *opened == pt);
        // Shared secret agrees both ways.
        assert(crypto::x25519(ourSk, theirPk) == crypto::x25519(theirSk, ourPk));

        // A degenerate (all-zero) peer public key makes X25519 fail; the seal
        // must refuse rather than encrypt under a zero key.
        crypto::Key32 zero{};
        assert(!crypto::boxSeal(pt, zero, ourSk).has_value());
        assert(!crypto::boxOpen(*sealed, zero, theirSk).has_value());
    }

    // ---- Ed25519 sign/verify (signature prepended) ----
    {
        const crypto::Key32 pub = key32("9ba3be755969516b0206cd5b1ecef4be76bc2a27d9e15557399dc7935eb1dc8a");
        const Bytes expectedSig = unhex("7ce449f3d83f242ec2936d2708a6ee94933c5ad953e31dd8543e92bfabae5e4114a00d913c83931df6a164d9fc6c026103a7ddb8f5f5f9a6603383d5ba009200");
        Bytes signedBlob(expectedSig);
        signedBlob.insert(signedBlob.end(), pt.begin(), pt.end());
        Bytes msg;
        assert(crypto::verify(signedBlob, pub, msg) && msg == pt);
        signedBlob[5] ^= 1;
        assert(!crypto::verify(signedBlob, pub, msg));
        // Round trip with a fresh key.
        auto kp = crypto::signGenerateKeyPair();
        assert(kp);
        auto s = crypto::sign(pt, kp->second);
        assert(s && crypto::verify(*s, kp->first, msg) && msg == pt);
    }

    // ---- SHA-256(key || pt) ----
    {
        crypto::Key32 key{};
        for (int i = 0; i < 32; ++i)
            key[static_cast<size_t>(i)] = static_cast<unsigned char>(i);
        Bytes a(key.begin(), key.end());
        assert(hex(crypto::sha256(a, pt)) == "2f2f7a870979661a2ef6d19852597eff5abf34b2c3d5c9f3c6bb608f0496e4b1");
    }

    // ---- X25519 key pair generation ----
    {
        auto a = crypto::generateKeyPair();
        auto b = crypto::generateKeyPair();
        assert(a && b);
        assert(crypto::x25519(a->privateKey, b->publicKey) == crypto::x25519(b->privateKey, a->publicKey));
    }

    // ---- protobuf round trips ----
    {
        using namespace proto;
        // varint
        Bytes v;
        putVarint(v, 300);
        assert(v.size() == 2 && v[0] == 0xac && v[1] == 0x02);
        Reader rd{ v.data(), v.data() + v.size(), true };
        assert(rd.varint() == 300 && rd.ok);

        // PunchHoleRequest: strings/bools at the field numbers rendezvous.proto assigns.
        const Bytes phr = encodePunchHoleRequest("123456789", true, "tok");
        Reader r2{ phr.data(), phr.data() + phr.size(), true };
        unsigned f = 0, w = 0;
        int seen = 0;
        std::uint64_t natType = 0, connType = 0, forceRelay = 0;
        while (r2.next(f, w)) {
            if (w == 0) {
                const std::uint64_t v = r2.varint();
                if (f == 2) natType = v;
                if (f == 4) connType = v;
                if (f == 8) forceRelay = v;
                continue;
            }
            const Bytes b = r2.bytes();
            if (f == 1) { assert(std::string(b.begin(), b.end()) == "123456789"); ++seen; }
            if (f == 6) { assert(std::string(b.begin(), b.end()) == "1.4.1"); ++seen; }
        }
        assert(seen == 2 && natType == 2 && connType == 0 && forceRelay == 1);

        // RelayResponse decode (uuid=2, relay_server=3, pk=5, refuse_reason=6)
        Bytes rr;
        putStringField(rr, 2, "uuid-1");
        putStringField(rr, 3, "1.2.3.4");
        putBytesField(rr, 5, pt);
        auto decoded = decodeRendezvous(encodeRendezvous(rr, 19));
        assert(decoded && decoded->kind == RendezvousKind::RelayResponse);
        assert(decoded->relayResponse.uuid == "uuid-1" && decoded->relayResponse.relayServer == "1.2.3.4");
        assert(decoded->relayResponse.pk == pt && decoded->relayResponse.refuseReason.empty());

        // PunchHoleResponse with OFFLINE failure
        Bytes ph;
        putVarintField(ph, 3, 2);
        decoded = decodeRendezvous(encodeRendezvous(ph, 11));
        assert(decoded && decoded->kind == RendezvousKind::PunchHoleResponse);
        assert(decoded->punchHoleResponse.failure == 2);

        // Peer messages: Hash, PublicKey, LoginResponse error, TestDelay raw
        PeerMessage pm;
        Bytes h;
        putStringField(h, 1, "salt");
        putStringField(h, 2, "chal");
        pm = decodePeerMessage(encodeRendezvous(h, 9));
        assert(pm.kind == PeerKind::Hash && pm.hash.salt == "salt" && pm.hash.challenge == "chal");
        Bytes lr;
        putStringField(lr, 1, "Wrong Password");
        pm = decodePeerMessage(encodeRendezvous(lr, 8));
        assert(pm.kind == PeerKind::LoginResponse && pm.loginResponse.error == "Wrong Password");
        Bytes td{ 0x08, 0x01 };
        pm = decodePeerMessage(encodeRendezvous(td, 5));
        assert(pm.kind == PeerKind::TestDelay && pm.raw == td);
        // Unknown field numbers are skipped, not fatal
        Bytes unknown;
        putVarintField(unknown, 99, 1);
        pm = decodePeerMessage(unknown);
        assert(pm.kind == PeerKind::Unknown);

        // LoginRequest carries the port_forward submessage at field 8
        const Bytes login = encodeLoginRequest("123456789", pt, "999", "rdpbox", "1.5.0", "Windows", "127.0.0.1", 3389);
        Reader r3{ login.data(), login.data() + login.size(), true };
        bool sawForward = false;
        while (r3.next(f, w)) {
            if (w != 2) { r3.skip(w); continue; }
            const Bytes b = r3.bytes();
            if (f == 8) {
                sawForward = true;
                Reader r4{ b.data(), b.data() + b.size(), true };
                unsigned f4 = 0, w4 = 0;
                std::uint64_t port = 0;
                std::string host;
                while (r4.next(f4, w4)) {
                    if (w4 == 0) { if (f4 == 2) port = r4.varint(); }
                    else { const Bytes x = r4.bytes(); if (f4 == 1) host.assign(x.begin(), x.end()); }
                }
                assert(host == "127.0.0.1" && port == 3389);
            }
        }
        assert(sawForward);
        // PortForwardChannel round trip (Message field 33, oneof inside)
        {
            proto::PortForwardChannel open;
            open.kind = proto::PortForwardChannel::Kind::Open;
            open.channelId = 7; open.host = "127.0.0.1"; open.port = 3389; open.window = 262144;
            const Bytes enc = proto::encodePortForwardChannel(open);
            pm = proto::decodePeerMessage(enc);
            assert(pm.kind == proto::PeerKind::PortForwardChannel);
            assert(pm.portForwardChannel.kind == proto::PortForwardChannel::Kind::Open);
            assert(pm.portForwardChannel.channelId == 7 && pm.portForwardChannel.host == "127.0.0.1");
            assert(pm.portForwardChannel.port == 3389 && pm.portForwardChannel.window == 262144);
            proto::PortForwardChannel data;
            data.kind = proto::PortForwardChannel::Kind::Data; data.channelId = 7; data.data = pt;
            pm = proto::decodePeerMessage(proto::encodePortForwardChannel(data));
            assert(pm.kind == proto::PeerKind::PortForwardChannel && pm.portForwardChannel.kind == proto::PortForwardChannel::Kind::Data);
            assert(pm.portForwardChannel.data == pt && pm.portForwardChannel.channelId == 7);
            proto::PortForwardChannel wu;
            wu.kind = proto::PortForwardChannel::Kind::WindowUpdate; wu.channelId = 7; wu.add = 131072;
            pm = proto::decodePeerMessage(proto::encodePortForwardChannel(wu));
            assert(pm.portForwardChannel.kind == proto::PortForwardChannel::Kind::WindowUpdate && pm.portForwardChannel.add == 131072);
            // multiplex login request sets PortForward.multiplex (field 3)
            const Bytes loginMux = proto::encodeLoginRequestMultiplex("1", pt, "2", "n", "v", "p", "127.0.0.1", 3389);
            Reader r5{ loginMux.data(), loginMux.data() + loginMux.size(), true };
            unsigned f5 = 0, w5 = 0; bool mux = false;
            while (r5.next(f5, w5)) {
                if (w5 != 2 || f5 != 8) { r5.skip(w5); continue; }
                const Bytes fwd = r5.bytes();
                Reader r6{ fwd.data(), fwd.data() + fwd.size(), true };
                unsigned f6 = 0, w6 = 0;
                while (r6.next(f6, w6)) { if (w6 == 0 && f6 == 3) mux = r6.varint() != 0; else r6.skip(w6); }
            }
            assert(mux);
        }
        // IdPk
        const IdPk idpk = *decodeIdPk(encodeIdPk("123456789", pt));
        assert(idpk.id == "123456789" && idpk.pk == pt);
    }

    return 0;
}
