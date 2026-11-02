#pragma once

// totem::mesh identity - opaque key material and the short PeerId derived from it.
//
// No real cryptography lives here: keys are opaque byte arrays, the simulator uses
// deterministic test keys, and peerIdOf() is a documented NON-cryptographic placeholder.

#include <array>
#include <cstdint>

namespace totem::mesh {

using PublicKey = std::array<uint8_t, 32>;
using PrivateKey = std::array<uint8_t, 32>;
using PeerId = std::array<uint8_t, 6>;

// Derive the PeerId (first 6 bytes of a well-distributed hash of the public key).
// NON-cryptographic placeholder: the hardware phase replaces this with a real
// cryptographic hash and MeshCore's on-air crypto.
PeerId peerIdOf(const PublicKey& pub);

struct Identity {
    PublicKey pub{};
    PrivateKey priv{};
    PeerId id{};

    // Reproducible test identity: pub and priv are expanded from `seed` (splitmix64),
    // then id = peerIdOf(pub). Same seed -> same keys; different seed -> different pub.
    static Identity deterministic(uint64_t seed);
};

}  // namespace totem::mesh
