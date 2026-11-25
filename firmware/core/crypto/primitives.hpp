#pragma once

// Thin C++ wrapper over Monocypher primitives used by the sealer, sealed-log signing, and
// identity (R3). Byte containers only; no key-management policy here. The device never holds
// a sealing private key (see sealer.hpp) -- these are the building blocks, not the policy.

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace totem::crypto {

using Key32 = std::array<uint8_t, 32>;
using Mac16 = std::array<uint8_t, 16>;
using Nonce24 = std::array<uint8_t, 24>;
using Sig64 = std::array<uint8_t, 64>;
using Hash64 = std::array<uint8_t, 64>;

// X25519 (RFC 7748).
Key32 x25519PublicKey(const Key32& sk);
Key32 x25519Shared(const Key32& sk, const Key32& theirPub);
// As above, but false when the result is all zero (theirPub is a low-order point, RFC 7748 6.1).
// Use this for any peer-supplied or provisioned key.
[[nodiscard]] bool x25519SharedChecked(Key32& out, const Key32& sk, const Key32& theirPub);

// XChaCha20-Poly1305 AEAD (24-byte nonce). cipher is sized to plain; mac is returned separately.
void aeadLock(std::vector<uint8_t>& cipherOut, Mac16& macOut, const Key32& key,
              const Nonce24& nonce, const std::vector<uint8_t>& ad,
              const std::vector<uint8_t>& plain);
// Returns false (and clears plainOut) if authentication fails.
bool aeadUnlock(std::vector<uint8_t>& plainOut, const Key32& key, const Nonce24& nonce,
                const std::vector<uint8_t>& ad, const Mac16& mac,
                const std::vector<uint8_t>& cipher);

// BLAKE2b-512.
Hash64 blake2b(const std::vector<uint8_t>& msg);

// Ed25519 (RFC 8032, SHA-512 variant). The Key32 is a 32-byte private seed; the expanded
// 64-byte secret key is derived internally and wiped.
Key32 ed25519PublicKey(const Key32& seed);
Sig64 ed25519Sign(const Key32& seed, const std::vector<uint8_t>& msg);
bool ed25519Check(const Key32& pub, const Sig64& sig, const std::vector<uint8_t>& msg);

// Constant-time equality of two 32-byte values (credential / tag compare, no early-out).
bool equal32(const Key32& a, const Key32& b);

// Zeroes secrets in a way the optimizer may not remove.
void wipe(void* p, std::size_t n);
template <std::size_t N>
void wipe(std::array<uint8_t, N>& a) { wipe(a.data(), N); }
inline void wipe(std::vector<uint8_t>& v) { wipe(v.data(), v.size()); }

// Keyed BLAKE2b with a 16-byte output, and its constant-time check.
Mac16 blake2bMac(const Key32& key, const std::vector<uint8_t>& msg);
bool blake2bMacOk(const Key32& key, const std::vector<uint8_t>& msg, const Mac16& mac);

}  // namespace totem::crypto
