#include "core/mesh/identity.hpp"

#include <cstddef>
#include <string>
#include <vector>

#include "core/crypto/primitives.hpp"

namespace totem::mesh {

namespace {

// splitmix64 step: advances `state` and returns a well-mixed 64-bit value.
uint64_t splitmix64(uint64_t& state) {
    uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

// Fill a 32-byte array with 4 little-endian splitmix64 words.
template <typename Key>
void fill(Key& out, uint64_t& state) {
    for (size_t w = 0; w < out.size() / 8; ++w) {
        const uint64_t v = splitmix64(state);
        for (size_t b = 0; b < 8; ++b) {
            out[w * 8 + b] = static_cast<uint8_t>(v >> (8 * b));
        }
    }
}

}  // namespace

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

Identity Identity::deterministic(uint64_t seed) {
    Identity ident;
    uint64_t state = seed;
    fill(ident.pub, state);
    fill(ident.priv, state);
    ident.id = peerIdOf(ident.pub);
    return ident;
}

}  // namespace totem::mesh
