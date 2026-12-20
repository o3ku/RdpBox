#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "common/rdp/RustDeskProto.h"

// The NaCl primitives RustDesk uses (crypto_secretbox, crypto_box,
// crypto_sign), built on OpenSSL 3 so no extra dependency is needed.
//   secretbox(m, n, k) = ChaCha20-Poly1305-IETF(m, n[16..24], HSalsa20(k, n[0..16]))
//   box(m, n, pk, sk)  = secretbox(m, n, HSalsa20(X25519(sk, pk), 0^16))
//   sign               = Ed25519, signature prepended to the message
namespace rdp::rustdesk::crypto
{
using Bytes = proto::Bytes;
using Key32 = std::array<unsigned char, 32>;

struct KeyPair
{
    Key32 publicKey{};
    Key32 privateKey{};
};

// Random 32-byte key, or an X25519 key pair. Returns nullopt when the DRBG fails.
std::optional<Key32> randomKey();
std::optional<KeyPair> generateKeyPair();

// X25519 shared secret.
std::optional<Key32> x25519(const Key32 &privateKey, const Key32 &peerPublicKey);

// crypto_secretbox: 16-byte Poly1305 tag prepended to the ciphertext.
Bytes secretbox(const Bytes &plaintext, const std::array<unsigned char, 24> &nonce, const Key32 &key);
std::optional<Bytes> secretboxOpen(const Bytes &ciphertext, const std::array<unsigned char, 24> &nonce, const Key32 &key);

// crypto_box: anonymous-DH sealed box from NaCl, zero nonce, as
// create_symmetric_key_msg does (sealed = box(key32, 0, theirPk, ourEphemeralSk)).
std::optional<Bytes> boxSeal(const Bytes &plaintext, const Key32 &theirPublicKey, const Key32 &ourEphemeralPrivate);
std::optional<Bytes> boxOpen(const Bytes &ciphertext, const Key32 &theirEphemeralPublic, const Key32 &ourEphemeralPrivate);

// Ed25519: returns signature(64) || message, and verifies such a blob.
std::optional<Bytes> sign(const Bytes &message, const Key32 &privateKey);
bool verify(const Bytes &signedBlob, const Key32 &publicKey, Bytes &messageOut);
std::optional<std::pair<Key32, Key32>> signGenerateKeyPair();

// Test hooks: the Salsa20 stages on their own, for the vector tests.
namespace detail {
Key32 hsalsa20(const Key32 &key, const unsigned char in[16]);
void salsa20Block(unsigned char out[64], const Key32 &key, const unsigned char nonce[8], std::uint64_t counter);
}

// SHA-256 of the concatenation; used for the login password hash.
Bytes sha256(const Bytes &a, const Bytes &b);
}
