#pragma once

#include <cstdint>
#include <vector>

#include "core/crypto/primitives.hpp"
#include "core/security/sealer.hpp"

namespace totem::security {

// Real ISealer: a public-key "sealed box" (fresh ephemeral X25519 + XChaCha20-Poly1305).
// The device seals to the owner's 32-byte X25519 PUBLIC key; only the matching private key,
// held OFF-device, recovers the plaintext. There is deliberately NO open() (see ISealer) --
// the device cannot read its own history back.
//
// Blob layout: ephPub(32) || nonce(24) || mac(16) || ciphertext(N).
//   shared = X25519(ephSk, ownerPub)                     (== X25519(ownerSk, ephPub) off-device)
//   key    = BLAKE2b(shared || ephPub || ownerPub)[0:32]
//   nonce  = BLAKE2b(ephPub || ownerPub)[0:24]           (unique: ephPub is fresh per record)
// A fresh ephemeral key per record gives per-record confidentiality and a unique (key,nonce).
//
// Ephemeral keys come from a BLAKE2b DRBG over (seed || counter). On HARDWARE the seed MUST be
// TRNG-derived (R3 spec S.6); in the desktop sim a fixed seed makes tests reproducible.
//
// NOTE: this is real crypto but NOT yet age-wire-format. Off-device decryption currently uses
// the companion/tooling; age-CLI interop is a later, verification-gated step (the `age` tool is
// not present in the sim environment, so interop cannot be proven here yet).
class RealSealer : public ISealer {
public:
    explicit RealSealer(crypto::Key32 seed) : seed_(seed) {}
    SealedRecord seal(const std::vector<uint8_t>& ownerPubKey,
                      const std::vector<uint8_t>& plaintext) override;

private:
    crypto::Key32 seed_;
    uint64_t counter_ = 0;
};

}  // namespace totem::security
