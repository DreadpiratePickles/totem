#pragma once

// X-Wing (ML-KEM-768 + X25519), draft-connolly-cfrg-xwing-kem-11: ENCAPSULATION ONLY. The watch holds
// the owner's public key and can make a shared secret for it; it cannot recover one. Key generation
// and decapsulation exist off-device (web/codec/sealed_log.js) and in test fixtures.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/crypto/entropy.hpp"
#include "core/crypto/primitives.hpp"

namespace totem::crypto {

inline constexpr std::size_t kXWingPublicKeyLen = 1216;   // pk_M(1184) || pk_X(32)
inline constexpr std::size_t kXWingCiphertextLen = 1120;  // ct_M(1088) || ct_X(32)
using XWingCiphertext = std::array<uint8_t, kXWingCiphertextLen>;

// Encapsulate(pk) with 64 bytes from `entropy`. False, with ct and ss zeroed, when pk has the wrong
// length, its ML-KEM half fails the FIPS 203 7.2 check, its X25519 half is a low-order point (stricter
// than the draft), or the entropy source is not ready.
[[nodiscard]] bool xwingEncapsulate(XWingCiphertext& ct, Key32& ss, const std::vector<uint8_t>& pk,
                                    IEntropy& entropy);

// The draft's combiner: SHA3-256(ss_M || ss_X || ct_X || pk_X || XWingLabel).
void xwingCombine(Key32& ss, const Key32& ssM, const Key32& ssX, const Key32& ctX, const Key32& pkX);

}  // namespace totem::crypto
