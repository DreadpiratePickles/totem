#include "core/security/real_sealer.hpp"

namespace totem::security {

namespace {

crypto::Key32 toKey32(const std::vector<uint8_t>& v) {
    crypto::Key32 k{};
    const std::size_t n = v.size() < 32 ? v.size() : 32;
    for (std::size_t i = 0; i < n; ++i) k[i] = v[i];
    return k;
}

template <std::size_t N>
std::array<uint8_t, N> firstN(const crypto::Hash64& h) {
    std::array<uint8_t, N> out{};
    for (std::size_t i = 0; i < N; ++i) out[i] = h[i];
    return out;
}

}  // namespace

SealedRecord RealSealer::seal(const std::vector<uint8_t>& ownerPubKey,
                              const std::vector<uint8_t>& plaintext) {
    const crypto::Key32 ownerPub = toKey32(ownerPubKey);

    // Ephemeral secret from the DRBG: BLAKE2b(seed || counter_LE). Fresh per record.
    std::vector<uint8_t> drbgIn(seed_.begin(), seed_.end());
    for (int i = 0; i < 8; ++i) {
        drbgIn.push_back(static_cast<uint8_t>((counter_ >> (8 * i)) & 0xFF));
    }
    ++counter_;
    const crypto::Key32 ephSk = firstN<32>(crypto::blake2b(drbgIn));
    const crypto::Key32 ephPub = crypto::x25519PublicKey(ephSk);
    const crypto::Key32 shared = crypto::x25519Shared(ephSk, ownerPub);

    std::vector<uint8_t> keyIn;
    keyIn.insert(keyIn.end(), shared.begin(), shared.end());
    keyIn.insert(keyIn.end(), ephPub.begin(), ephPub.end());
    keyIn.insert(keyIn.end(), ownerPub.begin(), ownerPub.end());
    const crypto::Key32 key = firstN<32>(crypto::blake2b(keyIn));

    std::vector<uint8_t> nonceIn;
    nonceIn.insert(nonceIn.end(), ephPub.begin(), ephPub.end());
    nonceIn.insert(nonceIn.end(), ownerPub.begin(), ownerPub.end());
    const crypto::Nonce24 nonce = firstN<24>(crypto::blake2b(nonceIn));

    std::vector<uint8_t> cipher;
    crypto::Mac16 mac{};
    crypto::aeadLock(cipher, mac, key, nonce, {}, plaintext);

    SealedRecord rec;
    rec.blob.reserve(32 + 24 + 16 + cipher.size());
    rec.blob.insert(rec.blob.end(), ephPub.begin(), ephPub.end());
    rec.blob.insert(rec.blob.end(), nonce.begin(), nonce.end());
    rec.blob.insert(rec.blob.end(), mac.begin(), mac.end());
    rec.blob.insert(rec.blob.end(), cipher.begin(), cipher.end());
    return rec;
}

}  // namespace totem::security
