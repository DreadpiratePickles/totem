#include "core/security/real_sealer.hpp"

#include <algorithm>

#include "core/crypto/primitives.hpp"

namespace totem::security {

namespace {

template <std::size_t N>
std::array<uint8_t, N> hashFirst(const std::vector<uint8_t>& in) {
    crypto::Hash64 h = crypto::blake2b(in);
    std::array<uint8_t, N> out{};
    std::copy_n(h.begin(), N, out.begin());
    crypto::wipe(h);
    return out;
}

template <typename C>
void append(std::vector<uint8_t>& out, const C& bytes) {
    out.insert(out.end(), bytes.begin(), bytes.end());
}

}  // namespace

SealedRecord RealSealer::seal(const std::vector<uint8_t>& ownerPubKey,
                              const std::vector<uint8_t>& plaintext) {
    crypto::Key32 ownerPub{};
    if (ownerPubKey.size() != ownerPub.size()) return {};
    std::copy(ownerPubKey.begin(), ownerPubKey.end(), ownerPub.begin());

    crypto::Key32 ephSk{};
    crypto::Key32 shared{};
    if (!entropy_.fill(ephSk.data(), ephSk.size())) return {};
    const crypto::Key32 ephPub = crypto::x25519PublicKey(ephSk);
    const bool sharedOk = crypto::x25519SharedChecked(shared, ephSk, ownerPub);
    crypto::wipe(ephSk);
    if (!sharedOk) return {};

    std::vector<uint8_t> keyIn;
    keyIn.reserve(96);  // no reallocation, so no stray copy of `shared`
    append(keyIn, shared);
    append(keyIn, ephPub);
    append(keyIn, ownerPub);
    crypto::Key32 key = hashFirst<32>(keyIn);
    crypto::wipe(shared);
    crypto::wipe(keyIn);

    std::vector<uint8_t> nonceIn;
    append(nonceIn, ephPub);
    append(nonceIn, ownerPub);
    const crypto::Nonce24 nonce = hashFirst<24>(nonceIn);

    std::vector<uint8_t> ad{kAlgX25519};
    append(ad, ephPub);
    append(ad, ownerPub);

    std::vector<uint8_t> cipher;
    crypto::Mac16 mac{};
    crypto::aeadLock(cipher, mac, key, nonce, ad, plaintext);
    crypto::wipe(key);

    SealedRecord rec;
    rec.blob.reserve(kHeaderLen + cipher.size());
    rec.blob.push_back(kAlgX25519);
    append(rec.blob, ephPub);
    append(rec.blob, nonce);
    append(rec.blob, mac);
    append(rec.blob, cipher);
    return rec;
}

}  // namespace totem::security
