#include "core/crypto/noise.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

extern "C" {
#include "monocypher.h"
}

namespace totem::crypto::noise {

namespace {

constexpr std::string_view kProtocol = "Noise_IKpsk2_25519_ChaChaPoly_BLAKE2b";
static_assert(kProtocol.size() <= 64);  // <= HASHLEN, so padded rather than hashed

constexpr std::size_t kTag = 16;
constexpr std::size_t kHashLen = 64;
constexpr std::size_t kBlockLen = 128;

const uint8_t* ptr(const std::vector<uint8_t>& v) { return v.empty() ? nullptr : v.data(); }

Nonce12 nonceOf(uint64_t n) {
    Nonce12 out{};
    for (std::size_t i = 0; i < 8; ++i) out[4 + i] = static_cast<uint8_t>(n >> (8 * i));
    return out;
}

// HMAC-BLAKE2b-512 (RFC 2104) with a 64-byte key over a || b. Not keyed BLAKE2b: Noise asks for HMAC.
void hmac(uint8_t out[kHashLen], const uint8_t key[kHashLen], const uint8_t* a, std::size_t aLen,
          const uint8_t* b, std::size_t bLen) {
    uint8_t pad[kBlockLen];
    uint8_t inner[kHashLen];
    crypto_blake2b_ctx ctx;
    for (std::size_t i = 0; i < kBlockLen; ++i)
        pad[i] = static_cast<uint8_t>((i < kHashLen ? key[i] : 0) ^ 0x36);
    crypto_blake2b_init(&ctx, kHashLen);
    crypto_blake2b_update(&ctx, pad, kBlockLen);
    if (aLen != 0) crypto_blake2b_update(&ctx, a, aLen);
    if (bLen != 0) crypto_blake2b_update(&ctx, b, bLen);
    crypto_blake2b_final(&ctx, inner);
    for (uint8_t& x : pad) x = static_cast<uint8_t>(x ^ 0x36 ^ 0x5c);
    crypto_blake2b_init(&ctx, kHashLen);
    crypto_blake2b_update(&ctx, pad, kBlockLen);
    crypto_blake2b_update(&ctx, inner, kHashLen);
    crypto_blake2b_final(&ctx, out);
    crypto_wipe(pad, sizeof pad);
    crypto_wipe(inner, sizeof inner);
}

// Noise HKDF. o3 may be null.
void hkdf(uint8_t o1[kHashLen], uint8_t o2[kHashLen], uint8_t* o3, const Hash64& ck, const uint8_t* ikm,
          std::size_t len) {
    uint8_t temp[kHashLen];
    hmac(temp, ck.data(), ikm, len, nullptr, 0);
    const uint8_t one = 1, two = 2, three = 3;
    hmac(o1, temp, &one, 1, nullptr, 0);
    hmac(o2, temp, o1, kHashLen, &two, 1);
    if (o3) hmac(o3, temp, o2, kHashLen, &three, 1);
    crypto_wipe(temp, sizeof temp);
}

}  // namespace

std::vector<uint8_t> aeadSealIetf(const Key32& key, const Nonce12& nonce, const std::vector<uint8_t>& ad,
                                  const std::vector<uint8_t>& plain) {
    std::vector<uint8_t> out(plain.size() + kTag);
    crypto_aead_ctx ctx;
    crypto_aead_init_ietf(&ctx, key.data(), nonce.data());
    crypto_aead_write(&ctx, out.data(), out.data() + plain.size(), ptr(ad), ad.size(), ptr(plain), plain.size());
    crypto_wipe(&ctx, sizeof ctx);
    return out;
}

bool aeadOpenIetf(std::vector<uint8_t>& plain, const Key32& key, const Nonce12& nonce,
                  const std::vector<uint8_t>& ad, const std::vector<uint8_t>& sealed) {
    plain.clear();
    if (sealed.size() < kTag) return false;
    const std::size_t len = sealed.size() - kTag;
    std::vector<uint8_t> out(len);
    crypto_aead_ctx ctx;
    crypto_aead_init_ietf(&ctx, key.data(), nonce.data());
    const int rc = crypto_aead_read(&ctx, out.empty() ? nullptr : out.data(), sealed.data() + len, ptr(ad),
                                    ad.size(), sealed.data(), len);
    crypto_wipe(&ctx, sizeof ctx);
    if (rc != 0) return false;
    plain = std::move(out);
    return true;
}

std::vector<uint8_t> sealAt(const Key32& key, uint64_t n, const std::vector<uint8_t>& ad,
                            const std::vector<uint8_t>& plain) {
    return aeadSealIetf(key, nonceOf(n), ad, plain);
}

bool openAt(std::vector<uint8_t>& plain, const Key32& key, uint64_t n, const std::vector<uint8_t>& ad,
            const std::vector<uint8_t>& sealed) {
    return aeadOpenIetf(plain, key, nonceOf(n), ad, sealed);
}

void rekey(Key32& key) {
    std::vector<uint8_t> out = sealAt(key, ~0ULL, {}, std::vector<uint8_t>(32, 0));
    std::copy_n(out.begin(), key.size(), key.begin());
    wipe(out);
}

IKpsk2::IKpsk2(const std::vector<uint8_t>& prologue, const Key32& sPriv, const Key32& sPub,
               const Key32& responderStatic, const Key32& psk)
    : s_(sPriv), psk_(psk), sPub_(sPub) {
    std::copy(kProtocol.begin(), kProtocol.end(), h_.begin());
    ck_ = h_;
    mixHash(ptr(prologue), prologue.size());
    mixHash(responderStatic.data(), responderStatic.size());  // pre-message: <- s
}

IKpsk2::~IKpsk2() {
    wipe(ck_);
    wipe(h_);
}

IKpsk2 IKpsk2::initiator(const std::vector<uint8_t>& prologue, const Key32& sPriv, const Key32& sPub,
                         const Key32& rs, const Key32& psk) {
    IKpsk2 hs(prologue, sPriv, sPub, rs, psk);
    hs.rs_ = rs;
    return hs;
}

IKpsk2 IKpsk2::responder(const std::vector<uint8_t>& prologue, const Key32& sPriv, const Key32& sPub,
                         const Key32& psk) {
    return IKpsk2(prologue, sPriv, sPub, sPub, psk);
}

void IKpsk2::mixHash(const uint8_t* p, std::size_t n) {
    crypto_blake2b_ctx ctx;
    crypto_blake2b_init(&ctx, kHashLen);
    crypto_blake2b_update(&ctx, h_.data(), h_.size());
    if (n != 0) crypto_blake2b_update(&ctx, p, n);
    crypto_blake2b_final(&ctx, h_.data());
}

void IKpsk2::mixKey(const uint8_t* ikm) {
    Hash64 ck{}, k{};
    hkdf(ck.data(), k.data(), nullptr, ck_, ikm, 32);
    ck_ = ck;
    std::copy_n(k.begin(), k_.b.size(), k_.b.begin());
    n_ = 0;
    wipe(ck);
    wipe(k);
}

void IKpsk2::mixKeyAndHash(const uint8_t* ikm) {
    Hash64 ck{}, th{}, k{};
    hkdf(ck.data(), th.data(), k.data(), ck_, ikm, 32);
    ck_ = ck;
    mixHash(th.data(), th.size());
    std::copy_n(k.begin(), k_.b.size(), k_.b.begin());
    n_ = 0;
    wipe(ck);
    wipe(th);
    wipe(k);
}

bool IKpsk2::mixDh(const Secret& priv, const Key32& pub) {
    Secret dh;
    if (!x25519SharedChecked(dh.b, priv.b, pub)) return false;
    mixKey(dh.b.data());
    return true;
}

// In a PSK handshake every "e" is hashed and also mixed into the key (section 9.2).
void IKpsk2::mixEphemeral(const Key32& pub) {
    mixHash(pub.data(), pub.size());
    mixKey(pub.data());
}

// k is never empty here: in IKpsk2 an "e" token has always been processed first.
void IKpsk2::encryptAndHash(std::vector<uint8_t>& out, const std::vector<uint8_t>& plain) {
    const std::vector<uint8_t> c = sealAt(k_.b, n_++, {h_.begin(), h_.end()}, plain);
    mixHash(c.data(), c.size());
    out.insert(out.end(), c.begin(), c.end());
}

bool IKpsk2::decryptAndHash(std::vector<uint8_t>& plain, const std::vector<uint8_t>& sealed) {
    if (!openAt(plain, k_.b, n_, {h_.begin(), h_.end()}, sealed)) return false;
    ++n_;
    mixHash(sealed.data(), sealed.size());
    return true;
}

bool IKpsk2::writeMessage1(std::vector<uint8_t>& out, const Key32& ePriv, const std::vector<uint8_t>& payload) {
    out.clear();
    e_ = Secret(ePriv);
    const Key32 ePub = x25519PublicKey(e_.b);
    out.insert(out.end(), ePub.begin(), ePub.end());
    mixEphemeral(ePub);
    if (!mixDh(e_, rs_)) return false;  // es
    encryptAndHash(out, {sPub_.begin(), sPub_.end()});
    if (!mixDh(s_, rs_)) return false;  // ss
    encryptAndHash(out, payload);
    return true;
}

bool IKpsk2::readMessage1(std::vector<uint8_t>& payload, const std::vector<uint8_t>& msg,
                          const Key32* expected) {
    payload.clear();
    if (msg.size() < kMsg1Overhead) return false;
    std::copy_n(msg.begin(), re_.size(), re_.begin());
    mixEphemeral(re_);
    if (!mixDh(s_, re_)) return false;  // es
    std::vector<uint8_t> rs;
    if (!decryptAndHash(rs, {msg.begin() + 32, msg.begin() + 80})) return false;
    std::copy_n(rs.begin(), rs_.size(), rs_.begin());
    if (expected && !equal32(*expected, rs_)) return false;
    if (!mixDh(s_, rs_)) return false;  // ss
    return decryptAndHash(payload, {msg.begin() + 80, msg.end()});
}

bool IKpsk2::writeMessage2(std::vector<uint8_t>& out, const Key32& ePriv, const std::vector<uint8_t>& payload) {
    out.clear();
    e_ = Secret(ePriv);
    const Key32 ePub = x25519PublicKey(e_.b);
    out.insert(out.end(), ePub.begin(), ePub.end());
    mixEphemeral(ePub);
    if (!mixDh(e_, re_)) return false;  // ee
    if (!mixDh(e_, rs_)) return false;  // se
    mixKeyAndHash(psk_.b.data());
    encryptAndHash(out, payload);
    return true;
}

bool IKpsk2::readMessage2(std::vector<uint8_t>& payload, const std::vector<uint8_t>& msg) {
    payload.clear();
    if (msg.size() < kMsg2Overhead) return false;
    std::copy_n(msg.begin(), re_.size(), re_.begin());
    mixEphemeral(re_);
    if (!mixDh(e_, re_)) return false;  // ee
    if (!mixDh(s_, re_)) return false;  // se
    mixKeyAndHash(psk_.b.data());
    return decryptAndHash(payload, {msg.begin() + 32, msg.end()});
}

void IKpsk2::split(Secret& toResponder, Secret& toInitiator) const {
    Hash64 a{}, b{};
    hkdf(a.data(), b.data(), nullptr, ck_, nullptr, 0);
    std::copy_n(a.begin(), 32, toResponder.b.begin());
    std::copy_n(b.begin(), 32, toInitiator.b.begin());
    wipe(a);
    wipe(b);
}

}  // namespace totem::crypto::noise
