#pragma once

// Release images are built with -DTOTEM_RELEASE. That path must not even compile
// this stand-in: the toy keystream is reversible by anyone who reads the source.
#if defined(TOTEM_RELEASE)
#error "SimSealer must not be compiled into release firmware. Use RealSealer."
#endif

#include "core/security/sealer.hpp"

namespace totem::security {

// !!! WARNING: SimSealer IS NOT CRYPTOGRAPHY AND IS NOT SECURE. !!!
//
// This is a host-test STAND-IN that exists only to exercise the data flow and the
// "seal-only / no on-device decrypt" lifecycle. It provides NO confidentiality,
// NO integrity, NO authentication. Its "keystream" is a trivial deterministic
// function of public bytes, so anyone can reverse it. It is NOT representative
// of the real age / X25519 STREAM sealer, which will implement this same ISealer
// in the crypto/hardware phase. NEVER ship this to a device that holds real data.
//
// Transform (for documentation only): blob = u32-LE(len(plaintext)) ||
//   (plaintext[i] XOR ks[i]), where ks is a toy LCG stream seeded from the
//   public key bytes, with every ks byte forced non-zero so no plaintext byte
//   ever maps to itself.
class SimSealer : public ISealer {
public:
    SealedRecord seal(const std::vector<uint8_t>& ownerPubKey,
                      const std::vector<uint8_t>& plaintext) override;
};

}  // namespace totem::security
