#include "core/mesh/identity.hpp"

#include <cstddef>
#include <string>
#include <vector>

#include "core/crypto/primitives.hpp"

namespace totem::mesh {

PeerId peerIdOf(const PublicKey& pub) {
    // Short routing/display handle = first 6 bytes of BLAKE2b(pub). The 32-byte public key
    // stays the real identity (see Contact and the contact store); this 48-bit id is NOT a
    // security identifier and must never be trusted alone to bind a key.
    const crypto::Hash64 h = crypto::blake2b(std::vector<uint8_t>(pub.begin(), pub.end()));
    PeerId id{};
    for (size_t i = 0; i < id.size(); ++i) id[i] = h[i];
    return id;
}

std::string safetyNumber(const PublicKey& a, const PublicKey& b) {
    // Order-independent: hash the two keys sorted lexicographically, so both parties agree.
    const bool aFirst = !(b < a);  // a <= b
    const PublicKey& lo = aFirst ? a : b;
    const PublicKey& hi = aFirst ? b : a;
    std::vector<uint8_t> in(lo.begin(), lo.end());
    in.insert(in.end(), hi.begin(), hi.end());
    const crypto::Hash64 h = crypto::blake2b(in);
    uint64_t v = 0;
    for (int i = 0; i < 6; ++i) v = (v << 8) | static_cast<uint64_t>(h[i]);
    v %= 1000000000000ULL;  // 12 decimal digits
    std::string d(12, '0');
    for (int i = 11; i >= 0; --i) {
        d[static_cast<size_t>(i)] = static_cast<char>('0' + v % 10);
        v /= 10;
    }
    return d.substr(0, 4) + " " + d.substr(4, 4) + " " + d.substr(8, 4);
}

std::optional<Identity> Identity::generate(crypto::IEntropy& entropy) {
    Identity ident;
    if (!entropy.fill(ident.priv.data(), ident.priv.size())) return std::nullopt;
    ident.pub = crypto::x25519PublicKey(ident.priv);
    ident.id = peerIdOf(ident.pub);
    return ident;
}

bool usableKey(const PublicKey& pub) {
    PrivateKey any{};  // clamped by X25519; a multiple of 8, so it takes every low-order point to zero
    any[0] = 8;
    PublicKey out{};
    const bool ok = crypto::x25519SharedChecked(out, any, pub);
    crypto::wipe(out);
    return ok;
}

}  // namespace totem::mesh
