#pragma once

#include <cstdint>
#include <vector>

#include "core/crypto/entropy.hpp"
#include "core/security/sealer.hpp"

namespace totem::security {

// Real ISealer: a public-key "sealed box" (fresh ephemeral X25519 + XChaCha20-Poly1305).
// The device seals to the owner's 32-byte X25519 PUBLIC key; only the matching private key,
// held OFF-device, recovers the plaintext. There is deliberately NO open() (see ISealer) --
// the device cannot read its own history back.
//
// Blob layout: alg(1) || ephPub(32) || nonce(24) || mac(16) || ciphertext(N), alg = kAlgX25519.
//   shared = X25519(ephSk, ownerPub)                     (== X25519(ownerSk, ephPub) off-device)
//   key    = BLAKE2b(shared || ephPub || ownerPub)[0:32]
//   nonce  = BLAKE2b(ephPub || ownerPub)[0:24]           (unique: ephPub is fresh per record)
//   ad     = alg || ephPub || ownerPub
// The ephemeral secret is 32 bytes straight from the entropy source, so no state has to survive a
// reboot. The secret, the shared point and the key are wiped before seal() returns.
//
// seal() returns an EMPTY blob (never a partial one) when the owner key is not 32 bytes, when it is
// a low-order point, or when the entropy source is not ready.
//
// NOTE: not age wire format. Off-device decryption uses the companion (web/codec/sealed_log.js).
class RealSealer : public ISealer {
public:
    static constexpr uint8_t kAlgX25519 = 0x01;
    static constexpr std::size_t kHeaderLen = 1 + 32 + 24 + 16;

    // `entropy` must outlive the sealer.
    explicit RealSealer(crypto::IEntropy& entropy) : entropy_(entropy) {}
    SealedRecord seal(const std::vector<uint8_t>& ownerPubKey,
                      const std::vector<uint8_t>& plaintext) override;

private:
    crypto::IEntropy& entropy_;
};

}  // namespace totem::security
