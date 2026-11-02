#include "core/mesh/identity.hpp"

#include <cstddef>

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
    // NON-cryptographic: FNV-1a over the key, then a splitmix64 finalizer so all
    // input bits influence the 6 output bytes. A real cryptographic hash and
    // MeshCore's on-air crypto replace this in the hardware phase.
    uint64_t h = 0xCBF29CE484222325ULL;
    for (uint8_t byte : pub) {
        h ^= byte;
        h *= 0x100000001B3ULL;
    }
    const uint64_t mixed = splitmix64(h);

    PeerId id{};
    for (size_t i = 0; i < id.size(); ++i) {
        id[i] = static_cast<uint8_t>(mixed >> (8 * i));
    }
    return id;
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
