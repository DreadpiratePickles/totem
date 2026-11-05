#pragma once

// totem::mesh identity - opaque key material and the short PeerId derived from it.
//
// Keys are opaque byte arrays and the simulator uses deterministic test keys (real key
// generation is a hardware-phase concern). peerIdOf() hashes with BLAKE2b, but the 6-byte id
// is a short routing/display handle, NOT the identity -- the full 32-byte PublicKey is.

#include <array>
#include <cstdint>
#include <string>

namespace totem::mesh {

using PublicKey = std::array<uint8_t, 32>;
using PrivateKey = std::array<uint8_t, 32>;
using PeerId = std::array<uint8_t, 6>;

// Derive the short PeerId = first 6 bytes of BLAKE2b(pub). This is a routing/display handle
// only, NOT a security identifier: the full 32-byte PublicKey is the identity, and the contact
// store treats a different pub for a known id as a key conflict (it never silently rebinds).
PeerId peerIdOf(const PublicKey& pub);

// A short, human-comparable safety number for out-of-band verification of a key binding (like
// Signal's safety numbers). Order-independent: both parties compute the same value from their two
// public keys. Rendered as 12 decimal digits in three space-separated groups of four.
std::string safetyNumber(const PublicKey& a, const PublicKey& b);

struct Identity {
    PublicKey pub{};
    PrivateKey priv{};
    PeerId id{};

    // Reproducible test identity: pub and priv are expanded from `seed` (splitmix64),
    // then id = peerIdOf(pub). Same seed -> same keys; different seed -> different pub.
    static Identity deterministic(uint64_t seed);
};

}  // namespace totem::mesh
