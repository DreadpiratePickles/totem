#include "core/crypto/primitives.hpp"

extern "C" {
#include "monocypher.h"
#include "monocypher-ed25519.h"
}

namespace totem::crypto {

Key32 x25519PublicKey(const Key32& sk) {
    Key32 pk{};
    crypto_x25519_public_key(pk.data(), sk.data());
    return pk;
}

Key32 x25519Shared(const Key32& sk, const Key32& theirPub) {
    Key32 shared{};
    crypto_x25519(shared.data(), sk.data(), theirPub.data());
    return shared;
}

bool x25519SharedChecked(Key32& out, const Key32& sk, const Key32& theirPub) {
    crypto_x25519(out.data(), sk.data(), theirPub.data());  // straight into `out`: no stray copy
    const Key32 zero{};
    if (!equal32(out, zero)) return true;
    wipe(out);
    return false;
}

void aeadLock(std::vector<uint8_t>& cipherOut, Mac16& macOut, const Key32& key,
              const Nonce24& nonce, const std::vector<uint8_t>& ad,
              const std::vector<uint8_t>& plain) {
    cipherOut.resize(plain.size());
    crypto_aead_lock(cipherOut.empty() ? nullptr : cipherOut.data(), macOut.data(), key.data(),
                     nonce.data(), ad.empty() ? nullptr : ad.data(), ad.size(),
                     plain.empty() ? nullptr : plain.data(), plain.size());
}

bool aeadUnlock(std::vector<uint8_t>& plainOut, const Key32& key, const Nonce24& nonce,
                const std::vector<uint8_t>& ad, const Mac16& mac,
                const std::vector<uint8_t>& cipher) {
    plainOut.resize(cipher.size());
    const int rc =
        crypto_aead_unlock(plainOut.empty() ? nullptr : plainOut.data(), mac.data(), key.data(),
                           nonce.data(), ad.empty() ? nullptr : ad.data(), ad.size(),
                           cipher.empty() ? nullptr : cipher.data(), cipher.size());
    if (rc != 0) {
        plainOut.clear();
        return false;
    }
    return true;
}

Hash64 blake2b(const std::vector<uint8_t>& msg) {
    Hash64 h{};
    crypto_blake2b(h.data(), h.size(), msg.empty() ? nullptr : msg.data(), msg.size());
    return h;
}

Key32 ed25519PublicKey(const Key32& seed) {
    uint8_t sk[64];
    Key32 pk{};
    Key32 seedCopy = seed;  // crypto_ed25519_key_pair wipes its seed argument
    crypto_ed25519_key_pair(sk, pk.data(), seedCopy.data());
    crypto_wipe(sk, sizeof sk);
    return pk;
}

Sig64 ed25519Sign(const Key32& seed, const std::vector<uint8_t>& msg) {
    uint8_t sk[64];
    uint8_t pk[32];
    Key32 seedCopy = seed;
    crypto_ed25519_key_pair(sk, pk, seedCopy.data());
    Sig64 sig{};
    crypto_ed25519_sign(sig.data(), sk, msg.empty() ? nullptr : msg.data(), msg.size());
    crypto_wipe(sk, sizeof sk);
    return sig;
}

bool ed25519Check(const Key32& pub, const Sig64& sig, const std::vector<uint8_t>& msg) {
    return crypto_ed25519_check(sig.data(), pub.data(), msg.empty() ? nullptr : msg.data(),
                                msg.size()) == 0;
}

void wipe(void* p, std::size_t n) {
    if (n != 0) crypto_wipe(p, n);
}

bool equal32(const Key32& a, const Key32& b) { return crypto_verify32(a.data(), b.data()) == 0; }

Mac16 blake2bMac(const Key32& key, const std::vector<uint8_t>& msg) {
    Mac16 mac{};
    crypto_blake2b_keyed(mac.data(), mac.size(), key.data(), key.size(), msg.empty() ? nullptr : msg.data(),
                         msg.size());
    return mac;
}

bool blake2bMacOk(const Key32& key, const std::vector<uint8_t>& msg, const Mac16& mac) {
    return crypto_verify16(blake2bMac(key, msg).data(), mac.data()) == 0;
}

}  // namespace totem::crypto
