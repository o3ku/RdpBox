#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// Hand-written protobuf encode/decode for the few RustDesk messages the relay
// tunnel needs. Field numbers are from rustdesk/libs/base/protos (rendezvous.proto
// and message.proto, 1.5.x); only the fields the tunnel reads or writes are
// represented. Unknown fields are skipped on decode.
namespace rdp::rustdesk::proto
{
using Bytes = std::vector<unsigned char>;

// ---- wire primitives ----
void putVarint(Bytes &out, std::uint64_t value);
void putTag(Bytes &out, unsigned field, unsigned wireType);
void putBytesField(Bytes &out, unsigned field, const Bytes &value);
void putBytesField(Bytes &out, unsigned field, const std::string &value);
void putStringField(Bytes &out, unsigned field, const std::string &value);
void putVarintField(Bytes &out, unsigned field, std::uint64_t value);
void putBoolField(Bytes &out, unsigned field, bool value);
void putMessageField(Bytes &out, unsigned field, const Bytes &encoded);

struct Reader
{
    const unsigned char *p = nullptr;
    const unsigned char *end = nullptr;
    bool ok = true;

    bool atEnd() const { return p >= end; }
    // Reads one tag; false at end or on wire error.
    bool next(unsigned &field, unsigned &wireType);
    std::uint64_t varint();
    Bytes bytes();
    bool skip(unsigned wireType);
};

// ---- rendezvous.proto ----
// PunchHoleRequest: only the fields the tunnel sets.
// PunchHoleRequest: only the fields the tunnel sets. token is the account
// token the public server requires before it will even answer a punch.
Bytes encodePunchHoleRequest(const std::string &id, bool forceRelay, const std::string &token);
// PunchHoleResponse: failure enum values, relay server and signed id+pk.
struct PunchHoleResponse
{
    int failure = 0;              // 0 = none reported, 2 OFFLINE, 3 LICENSE_MISMATCH, 4 LICENSE_OVERUSE
    std::string otherFailure;
    std::string relayServer;
    Bytes pk;                     // signed IdPk, set when a relay is offered
    bool hasSocketAddr = false;   // direct address offered (tunnel ignores it)
};
std::optional<PunchHoleResponse> decodePunchHoleResponse(const Bytes &in);
// RelayResponse
struct RelayResponse
{
    std::string uuid;
    std::string relayServer;
    Bytes pk;                     // signed IdPk of the controlled peer
    std::string refuseReason;
};
std::optional<RelayResponse> decodeRelayResponse(const Bytes &in);
Bytes encodeRequestRelay(const std::string &id, const std::string &uuid, int connType);

// RendezvousMessage wrapper: which oneof the message carries.
enum class RendezvousKind
{
    Unknown,
    PunchHoleResponse,
    RelayResponse,
    KeyExchange,
};
struct RendezvousMessage
{
    RendezvousKind kind = RendezvousKind::Unknown;
    PunchHoleResponse punchHoleResponse;
    RelayResponse relayResponse;
    Bytes keyExchangeSignedPk;   // hbbs -> client: signature(64) || x25519 public key(32)
};
Bytes encodeRendezvous(const Bytes &field, unsigned fieldNumber);
// KeyExchange client -> hbbs: keys = [ephemeral x25519 public key, box-sealed session key].
Bytes encodeKeyExchangeReply(const Bytes &asymmetricValue, const Bytes &symmetricValue);
std::optional<RendezvousMessage> decodeRendezvous(const Bytes &in);

// ---- message.proto (peer session) ----
// SignedId: bytes id = 1, holding a signature-first signed IdPk.
struct SignedId
{
    Bytes id;
};
struct PublicKey
{
    Bytes asymmetricValue;
    Bytes symmetricValue;
};
struct Hash
{
    std::string salt;
    std::string challenge;
};
struct LoginResponse
{
    std::string error;   // non-empty: login refused, this is the reason
};
// PortForwardChannel (Message field 33): the multiplexed tunnel 1.5 peers
// expect. The controller opens a channel, the peer confirms with its window,
// then Data frames flow both ways under that window.
struct PortForwardChannel
{
    enum class Kind { Unknown, Open, Opened, Data, Close, WindowUpdate } kind = Kind::Unknown;
    std::int32_t channelId = 0;
    std::string host;             // Open
    std::int32_t port = 0;        // Open
    std::uint32_t window = 0;     // Open / Opened
    bool success = false;         // Opened
    std::string message;          // Opened (reason on failure)
    Bytes data;                   // Data
    std::uint32_t add = 0;        // WindowUpdate
};
Bytes encodePortForwardChannel(const PortForwardChannel &m);
PortForwardChannel decodePortForwardChannel(const Bytes &in);
Bytes encodeLoginRequestMultiplex(const std::string &username, const Bytes &password,
                                  const std::string &myId, const std::string &myName,
                                  const std::string &version, const std::string &platform,
                                  const std::string &forwardHost, int forwardPort);
// Message wrapper: only the variants the tunnel exchanges.
enum class PeerKind
{
    Unknown,
    SignedId,
    PublicKey,
    Hash,
    LoginRequest,
    LoginResponse,
    TestDelay,
    Misc,
    PortForwardChannel,
};
struct PeerMessage
{
    PeerKind kind = PeerKind::Unknown;
    Bytes raw;           // the encoded submessage, for echo (TestDelay)
    SignedId signedId;
    PublicKey publicKey;
    Hash hash;
    LoginResponse loginResponse;
    PortForwardChannel portForwardChannel;
};
PeerMessage decodePeerMessage(const Bytes &in);
Bytes encodeSignedId(const SignedId &m);
Bytes encodePublicKey(const PublicKey &m);
Bytes encodeLoginRequest(const std::string &username, const Bytes &password,
                         const std::string &myId, const std::string &myName,
                         const std::string &version, const std::string &platform,
                         const std::string &forwardHost, int forwardPort);
Bytes encodeEmptyPeerMessage();
// IdPk
Bytes encodeIdPk(const std::string &id, const Bytes &pk);
struct IdPk
{
    std::string id;
    Bytes pk;
};
std::optional<IdPk> decodeIdPk(const Bytes &in);
}
