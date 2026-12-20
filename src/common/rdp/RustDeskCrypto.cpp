#include "RustDeskCrypto.h"

#include <openssl/evp.h>
#include <openssl/rand.h>

#include <cstring>
#include <memory>

namespace rdp::rustdesk::crypto
{
namespace
{
constexpr char kSigma[16] = { 'e', 'x', 'p', 'a', 'n', 'd', ' ', '3', '2', '-', 'b', 'y', 't', 'e', ' ', 'k' };

struct MdCtxDel
{
    void operator()(EVP_MD_CTX *c) const { EVP_MD_CTX_free(c); }
};
struct CipherCtxDel
{
    void operator()(EVP_CIPHER_CTX *c) const { EVP_CIPHER_CTX_free(c); }
};
using MdCtx = std::unique_ptr<EVP_MD_CTX, MdCtxDel>;
using CipherCtx = std::unique_ptr<EVP_CIPHER_CTX, CipherCtxDel>;

// HSalsa20(key, in16): the Salsa20 core without the final addition, output
// words x0 x5 x10 x15 x6 x7 x8 x9 (D. J. Bernstein, "Salsa20 specification").
// OpenSSL exposes Salsa20 only as a stream cipher, hence the hand-rolled core.
}
namespace detail
{
// The Salsa20 double round, as transcribed from libsodium crypto_core/hsalsa20/ref2.
struct SalsaState
{
    std::uint32_t x[16];
};

void salsaDoubleRound(SalsaState &s)
{
    auto rotl = [](std::uint32_t v, int c) { return v << c | v >> (32 - c); };
    auto &x = s.x;
    for (int i = 20; i > 0; i -= 2) {
        x[4] ^= rotl(x[0] + x[12], 7);
        x[8] ^= rotl(x[4] + x[0], 9);
        x[12] ^= rotl(x[8] + x[4], 13);
        x[0] ^= rotl(x[12] + x[8], 18);
        x[9] ^= rotl(x[5] + x[1], 7);
        x[13] ^= rotl(x[9] + x[5], 9);
        x[1] ^= rotl(x[13] + x[9], 13);
        x[5] ^= rotl(x[1] + x[13], 18);
        x[14] ^= rotl(x[10] + x[6], 7);
        x[2] ^= rotl(x[14] + x[10], 9);
        x[6] ^= rotl(x[2] + x[14], 13);
        x[10] ^= rotl(x[6] + x[2], 18);
        x[3] ^= rotl(x[15] + x[11], 7);
        x[7] ^= rotl(x[3] + x[15], 9);
        x[11] ^= rotl(x[7] + x[3], 13);
        x[15] ^= rotl(x[11] + x[7], 18);
        x[1] ^= rotl(x[0] + x[3], 7);
        x[2] ^= rotl(x[1] + x[0], 9);
        x[3] ^= rotl(x[2] + x[1], 13);
        x[0] ^= rotl(x[3] + x[2], 18);
        x[6] ^= rotl(x[5] + x[4], 7);
        x[7] ^= rotl(x[6] + x[5], 9);
        x[4] ^= rotl(x[7] + x[6], 13);
        x[5] ^= rotl(x[4] + x[7], 18);
        x[11] ^= rotl(x[10] + x[9], 7);
        x[8] ^= rotl(x[11] + x[10], 9);
        x[9] ^= rotl(x[8] + x[11], 13);
        x[10] ^= rotl(x[9] + x[8], 18);
        x[12] ^= rotl(x[15] + x[14], 7);
        x[13] ^= rotl(x[12] + x[15], 9);
        x[14] ^= rotl(x[13] + x[12], 13);
        x[15] ^= rotl(x[14] + x[13], 18);
    }
}

std::uint32_t load32(const unsigned char *p)
{
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8
        | static_cast<std::uint32_t>(p[2]) << 16 | static_cast<std::uint32_t>(p[3]) << 24;
}

void store32(unsigned char *p, std::uint32_t v)
{
    p[0] = static_cast<unsigned char>(v);
    p[1] = static_cast<unsigned char>(v >> 8);
    p[2] = static_cast<unsigned char>(v >> 16);
    p[3] = static_cast<unsigned char>(v >> 24);
}

SalsaState salsaInit(const Key32 &key, const unsigned char *nonce)
{
    SalsaState s;
    s.x[0] = load32(reinterpret_cast<const unsigned char *>(kSigma));
    s.x[5] = load32(reinterpret_cast<const unsigned char *>(kSigma) + 4);
    s.x[10] = load32(reinterpret_cast<const unsigned char *>(kSigma) + 8);
    s.x[15] = load32(reinterpret_cast<const unsigned char *>(kSigma) + 12);
    for (int i = 0; i < 4; ++i)
        s.x[1 + i] = load32(key.data() + 4 * i);
    for (int i = 0; i < 4; ++i)
        s.x[11 + i] = load32(key.data() + 16 + 4 * i);
    s.x[6] = nonce ? load32(nonce) : 0;
    s.x[7] = nonce ? load32(nonce + 4) : 0;
    s.x[8] = 0;
    s.x[9] = 0;
    return s;
}

// HSalsa20(key, in16): the double round without the final addition, output x0 x5 x10 x15 x6 x7 x8 x9.
Key32 hsalsa20(const Key32 &key, const unsigned char in[16])
{
    SalsaState s = salsaInit(key, nullptr);
    s.x[6] = load32(in);
    s.x[7] = load32(in + 4);
    s.x[8] = load32(in + 8);
    s.x[9] = load32(in + 12);
    salsaDoubleRound(s);
    Key32 out{};
    const int idx[8] = { 0, 5, 10, 15, 6, 7, 8, 9 };
    for (int i = 0; i < 8; ++i)
        store32(out.data() + 4 * i, s.x[idx[i]]);
    return out;
}

// Salsa20/20 stream: one 64-byte block at the given 64-bit counter.
void salsa20Block(unsigned char out[64], const Key32 &key, const unsigned char nonce[8], std::uint64_t counter)
{
    SalsaState s = salsaInit(key, nonce);
    s.x[8] = static_cast<std::uint32_t>(counter);
    s.x[9] = static_cast<std::uint32_t>(counter >> 32);
    SalsaState w = s;
    salsaDoubleRound(w);
    for (int i = 0; i < 16; ++i)
        store32(out + 4 * i, w.x[i] + s.x[i]);
}
}

namespace
{
using detail::hsalsa20;
using detail::salsa20Block;
using detail::load32;
// XSalsa20 keystream XOR, block-aligned offsets only (callers pass 32 or 0).
void salsa20Xor(unsigned char *data, std::size_t len, const Key32 &key, const unsigned char nonce[8], std::uint64_t counter)
{
    unsigned char block[64];
    while (len > 0) {
        salsa20Block(block, key, nonce, counter++);
        const std::size_t n = len < 64 ? len : 64;
        for (std::size_t i = 0; i < n; ++i)
            data[i] ^= block[i];
        data += n;
        len -= n;
    }
}

// Poly1305 one-shot over the concatenation of two buffers.
std::optional<std::array<unsigned char, 16>> poly1305(const Bytes &a, const Bytes &b, const unsigned char key[32])
{
    EVP_MAC *mac = EVP_MAC_fetch(nullptr, "Poly1305", nullptr);
    EVP_MAC_CTX *ctx = mac ? EVP_MAC_CTX_new(mac) : nullptr;
    std::optional<std::array<unsigned char, 16>> out;
    if (ctx && EVP_MAC_init(ctx, key, 32, nullptr) == 1
        && (a.empty() || EVP_MAC_update(ctx, a.data(), a.size()) == 1)
        && (b.empty() || EVP_MAC_update(ctx, b.data(), b.size()) == 1)) {
        std::array<unsigned char, 16> tag{};
        size_t len = 16;
        if (EVP_MAC_final(ctx, tag.data(), &len, sizeof tag) == 1 && len == 16)
            out = tag;
    }
    EVP_MAC_CTX_free(ctx);
    EVP_MAC_free(mac);
    return out;
}

constexpr std::size_t kZeroBytes = 32;   // crypto_secretbox_ZEROBYTES

// crypto_secretbox as libsodium's crypto_secretbox_detached does it:
// subkey = HSalsa20(key, nonce[0..16]); block0 = (32 zero bytes || first 32
// message bytes) XORed with the Salsa20 stream at nonce[16..24]; Poly1305 key
// = block0[0..32]; ciphertext = remaining stream; tag = Poly1305(ciphertext).
std::optional<Bytes> secretboxRaw(bool encrypt, const Bytes &input,
                                  const std::array<unsigned char, 24> &nonce, const Key32 &key)
{
    const Key32 subkey = hsalsa20(key, nonce.data());
    const unsigned char *n8 = nonce.data() + 16;

    if (encrypt) {
        unsigned char block0[64] = {};
        const std::size_t head = input.size() < 32 ? input.size() : 32;
        std::memcpy(block0 + kZeroBytes, input.data(), head);
        salsa20Xor(block0, 64, subkey, n8, 0);

        Bytes ciphertext(input.size());
        std::memcpy(ciphertext.data(), block0 + kZeroBytes, head);
        if (input.size() > 32) {
            std::memcpy(ciphertext.data() + 32, input.data() + 32, input.size() - 32);
            salsa20Xor(ciphertext.data() + 32, input.size() - 32, subkey, n8, 1);
        }

        const auto tag = poly1305(ciphertext, {}, block0);
        if (!tag)
            return std::nullopt;
        Bytes out(16 + ciphertext.size());
        std::memcpy(out.data(), tag->data(), 16);
        std::memcpy(out.data() + 16, ciphertext.data(), ciphertext.size());
        return out;
    }

    if (input.size() < 16)
        return std::nullopt;
    const Bytes ciphertext(input.begin() + 16, input.end());
    // The Poly1305 key is the first 32 bytes of the keystream at block 0,
    // which is block0 before any plaintext is XORed in.
    unsigned char block0[64] = {};
    salsa20Xor(block0, 64, subkey, n8, 0);
    const auto tag = poly1305(ciphertext, {}, block0);
    if (!tag || std::memcmp(tag->data(), input.data(), 16) != 0)
        return std::nullopt;   // authentication failed
    Bytes plaintext(ciphertext.size());
    const std::size_t head = ciphertext.size() < 32 ? ciphertext.size() : 32;
    std::memcpy(plaintext.data(), block0 + kZeroBytes, head);
    for (std::size_t i = 0; i < head; ++i)
        plaintext[i] = static_cast<unsigned char>(ciphertext[i] ^ block0[kZeroBytes + i]);
        if (ciphertext.size() > 32) {
            std::memcpy(plaintext.data() + 32, ciphertext.data() + 32, ciphertext.size() - 32);
            salsa20Xor(plaintext.data() + 32, ciphertext.size() - 32, subkey, n8, 1);
        }
    return plaintext;
}

// crypto_box_beforenm: HSalsa20(shared, 0^16) with sigma as the constant,
// i.e. the plain Salsa20 key setup on the shared secret (libsodium
// crypto_box/crypto_box_beforenm.c -> crypto_core_hsalsa20(k, ZERO, s, sigma)).
// nullopt on a degenerate peer key: the caller must not encrypt with a
// zero key (which would send the session key in the clear).
std::optional<Key32> beforenm(const Key32 &sk, const Key32 &pk)
{
    // crypto_box_beforenm: HSalsa20 of the X25519 shared secret with the
    // "expand 32-byte k" constant in the nonce position (libsodium crypto_box/crypto_box.c).
    auto shared = x25519(sk, pk);
    if (!shared)
        return std::nullopt;
    const unsigned char zero16[16] = {};
    return hsalsa20(*shared, zero16);
}
}

std::optional<Key32> randomKey()
{
    Key32 k{};
    if (RAND_bytes(k.data(), 32) != 1)
        return std::nullopt;
    return k;
}

// EVP_PKEY_keygen_from_name is 3.3+; the ctx form works on every OpenSSL 3.
std::optional<KeyPair> generateKeyPair()
{
    KeyPair kp;
    EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_X25519, nullptr);
    EVP_PKEY *pkey = nullptr;
    size_t len = 32;
    const bool ok = ctx
        && EVP_PKEY_keygen_init(ctx) == 1
        && EVP_PKEY_keygen(ctx, &pkey) == 1
        && EVP_PKEY_get_raw_public_key(pkey, kp.publicKey.data(), &len) == 1 && len == 32
        && (len = 32, EVP_PKEY_get_raw_private_key(pkey, kp.privateKey.data(), &len) == 1) && len == 32;
    EVP_PKEY_free(pkey);
    EVP_PKEY_CTX_free(ctx);
    if (!ok)
        return std::nullopt;
    return kp;
}

std::optional<Key32> x25519(const Key32 &privateKey, const Key32 &peerPublicKey)
{
    EVP_PKEY *sk = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, privateKey.data(), 32);
    EVP_PKEY *pk = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, peerPublicKey.data(), 32);
    EVP_PKEY_CTX *ctx = sk ? EVP_PKEY_CTX_new(sk, nullptr) : nullptr;
    Key32 out{};
    size_t len = 32;
    const bool ok = ctx && pk
        && EVP_PKEY_derive_init(ctx) == 1
        && EVP_PKEY_derive_set_peer(ctx, pk) == 1
        && EVP_PKEY_derive(ctx, out.data(), &len) == 1 && len == 32;
    EVP_PKEY_CTX_free(ctx);
    EVP_PKEY_free(sk);
    EVP_PKEY_free(pk);
    if (!ok)
        return std::nullopt;
    return out;
}

Bytes secretbox(const Bytes &plaintext, const std::array<unsigned char, 24> &nonce, const Key32 &key)
{
    auto out = secretboxRaw(true, plaintext, nonce, key);
    return out ? *out : Bytes{};
}

std::optional<Bytes> secretboxOpen(const Bytes &ciphertext, const std::array<unsigned char, 24> &nonce, const Key32 &key)
{
    return secretboxRaw(false, ciphertext, nonce, key);
}

std::optional<Bytes> boxSeal(const Bytes &plaintext, const Key32 &theirPublicKey, const Key32 &ourEphemeralPrivate)
{
    // crypto_box (not sealedbox): zero nonce, key = beforenm(ourSk, theirPk),
    // exactly as create_symmetric_key_msg seals the session key.
    const std::optional<Key32> k = beforenm(ourEphemeralPrivate, theirPublicKey);
    if (!k)
        return std::nullopt;
    const std::array<unsigned char, 24> zeroNonce{};
    return secretboxRaw(true, plaintext, zeroNonce, *k);
}

std::optional<Bytes> boxOpen(const Bytes &ciphertext, const Key32 &theirEphemeralPublic, const Key32 &ourEphemeralPrivate)
{
    const std::optional<Key32> k = beforenm(ourEphemeralPrivate, theirEphemeralPublic);
    if (!k)
        return std::nullopt;
    const std::array<unsigned char, 24> zeroNonce{};
    return secretboxRaw(false, ciphertext, zeroNonce, *k);
}

std::optional<Bytes> sign(const Bytes &message, const Key32 &privateKey)
{
    EVP_PKEY *sk = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, privateKey.data(), 32);
    MdCtx ctx(EVP_MD_CTX_new());
    if (!sk || !ctx) {
        EVP_PKEY_free(sk);
        return std::nullopt;
    }
    size_t sigLen = 64;
    Bytes out(64 + message.size());
    const bool ok = EVP_DigestSignInit(ctx.get(), nullptr, nullptr, nullptr, sk) == 1
        && EVP_DigestSign(ctx.get(), out.data(), &sigLen, message.data(), message.size()) == 1
        && sigLen == 64;
    EVP_PKEY_free(sk);
    if (!ok)
        return std::nullopt;
    std::memcpy(out.data() + 64, message.data(), message.size());
    return out;
}

bool verify(const Bytes &signedBlob, const Key32 &publicKey, Bytes &messageOut)
{
    if (signedBlob.size() <= 64)
        return false;
    EVP_PKEY *pk = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, publicKey.data(), 32);
    MdCtx ctx(EVP_MD_CTX_new());
    if (!pk || !ctx) {
        EVP_PKEY_free(pk);
        return false;
    }
    const unsigned char *sig = signedBlob.data();
    const unsigned char *msg = signedBlob.data() + 64;
    const size_t msgLen = signedBlob.size() - 64;
    const bool ok = EVP_DigestVerifyInit(ctx.get(), nullptr, nullptr, nullptr, pk) == 1
        && EVP_DigestVerify(ctx.get(), sig, 64, msg, msgLen) == 1;
    if (ok)
        messageOut.assign(msg, msg + msgLen);
    EVP_PKEY_free(pk);
    return ok;
}

std::optional<std::pair<Key32, Key32>> signGenerateKeyPair()
{
    Key32 pub{}, priv{};
    EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_ED25519, nullptr);
    EVP_PKEY *pkey = nullptr;
    size_t len = 32;
    const bool ok = ctx
        && EVP_PKEY_keygen_init(ctx) == 1
        && EVP_PKEY_keygen(ctx, &pkey) == 1
        && EVP_PKEY_get_raw_public_key(pkey, pub.data(), &len) == 1 && len == 32
        && (len = 32, EVP_PKEY_get_raw_private_key(pkey, priv.data(), &len) == 1) && len == 32;
    EVP_PKEY_free(pkey);
    EVP_PKEY_CTX_free(ctx);
    if (!ok)
        return std::nullopt;
    return std::make_pair(pub, priv);
}

Bytes sha256(const Bytes &a, const Bytes &b)
{
    Bytes out(32);
    MdCtx ctx(EVP_MD_CTX_new());
    if (!ctx)
        return out;
    unsigned int len = 0;
    if (!(EVP_DigestInit_ex(ctx.get(), EVP_sha256(), nullptr) == 1
          && (a.empty() || EVP_DigestUpdate(ctx.get(), a.data(), a.size()) == 1)
          && (b.empty() || EVP_DigestUpdate(ctx.get(), b.data(), b.size()) == 1)
          && EVP_DigestFinal_ex(ctx.get(), out.data(), &len) == 1))
        out.assign(32, 0);
    return out;
}
}
