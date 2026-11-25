#pragma once

// totem::mesh identity - opaque key material and the short PeerId derived from it.
//
// The key pair is X25519. The private half comes from an IEntropy (the TRNG on the device); seeded
// test identities live in firmware/fixtures. peerIdOf() hashes with BLAKE2b, but the 6-byte id
// is a short routing/display handle, NOT the identity -- the full 32-byte PublicKey is.

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "core/crypto/entropy.hpp"
#include "core/crypto/primitives.hpp"

namespace totem::mesh {

using PublicKey = std::array<uint8_t, 32>;
using PrivateKey = std::array<uint8_t, 32>;
using PeerId = std::array<uint8_t, 6>;

// Derive the short PeerId = first 6 bytes of BLAKE2b(pub). This is a routing/display handle
// only, NOT a security identifier: the full 32-byte PublicKey is the identity, and the contact
// store treats a different pub for a known id as a key conflict (it never silently rebinds).
PeerId peerIdOf(const PublicKey& pub);

// False for a low-order point: X25519 with it is zero whatever the private key, so no key can be agreed.
bool usableKey(const PublicKey& pub);

// A short, human-comparable safety number for out-of-band verification of a key binding (like
// Signal's safety numbers). Order-independent: both parties compute the same value from their two
// public keys. Rendered as 12 decimal digits in three space-separated groups of four.
std::string safetyNumber(const PublicKey& a, const PublicKey& b);

struct Identity {
    PublicKey pub{};
    PrivateKey priv{};
    PeerId id{};

    ~Identity() { crypto::wipe(priv); }  // every copy wipes its own

    // Fresh key pair: pub = X25519(priv, base point), id = peerIdOf(pub). nullopt when the entropy
    // source is not ready; there is no fallback.
    static std::optional<Identity> generate(crypto::IEntropy& entropy);
};

}  // namespace totem::mesh
