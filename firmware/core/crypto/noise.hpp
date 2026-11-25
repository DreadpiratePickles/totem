#pragma once

// Noise_IKpsk2_25519_ChaChaPoly_BLAKE2b (Noise revision 34), by hand over Monocypher.
//
//   <- s
//   ...
//   -> e, es, s, ss
//   <- e, ee, se, psk
//
// Policy-free: no clock, no radio, no randomness. The caller draws the ephemeral private keys from
// an IEntropy and passes them in. Proven against the published cacophony vector and RFC 8439
// (tests/crypto/test_noise.cpp). Every Diffie-Hellman rejects an all-zero result.
//
// A false return means the state is unusable; drop it (or the copy it was tried on).

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/crypto/primitives.hpp"

namespace totem::crypto::noise {

// A 32-byte secret that zeroes itself. Copies are allowed and each copy zeroes itself.
struct Secret {
    Key32 b{};
    Secret() = default;
    explicit Secret(const Key32& k) : b(k) {}
    Secret(const Secret&) = default;
    Secret& operator=(const Secret&) = default;
    ~Secret() { wipe(b); }
};

using Nonce12 = std::array<uint8_t, 12>;

// RFC 8439 ChaCha20-Poly1305. Output is ciphertext || 16-byte tag.
std::vector<uint8_t> aeadSealIetf(const Key32& key, const Nonce12& nonce, const std::vector<uint8_t>& ad,
                                  const std::vector<uint8_t>& plain);
// False on a short input or a bad tag; `plain` is then empty.
[[nodiscard]] bool aeadOpenIetf(std::vector<uint8_t>& plain, const Key32& key, const Nonce12& nonce,
                                const std::vector<uint8_t>& ad, const std::vector<uint8_t>& sealed);

// Noise ENCRYPT / DECRYPT: nonce = 32 zero bits || n as 64-bit little endian.
std::vector<uint8_t> sealAt(const Key32& key, uint64_t n, const std::vector<uint8_t>& ad,
                            const std::vector<uint8_t>& plain);
[[nodiscard]] bool openAt(std::vector<uint8_t>& plain, const Key32& key, uint64_t n,
                          const std::vector<uint8_t>& ad, const std::vector<uint8_t>& sealed);
// Noise REKEY: one-way, in place.
void rekey(Key32& key);

class IKpsk2 {
public:
    static constexpr std::size_t kMsg1Overhead = 32 + 48 + 16;
    static constexpr std::size_t kMsg2Overhead = 32 + 16;

    // rs is the responder's static public key, known to both sides.
    static IKpsk2 initiator(const std::vector<uint8_t>& prologue, const Key32& sPriv, const Key32& sPub,
                            const Key32& rs, const Key32& psk);
    static IKpsk2 responder(const std::vector<uint8_t>& prologue, const Key32& sPriv, const Key32& sPub,
                            const Key32& psk);
    IKpsk2(const IKpsk2&) = default;
    IKpsk2& operator=(const IKpsk2&) = default;
    ~IKpsk2();

    // Initiator.
    [[nodiscard]] bool writeMessage1(std::vector<uint8_t>& out, const Key32& ePriv,
                                     const std::vector<uint8_t>& payload);
    [[nodiscard]] bool readMessage2(std::vector<uint8_t>& payload, const std::vector<uint8_t>& msg);
    // Responder. When `expected` is given and the initiator's static differs, stops after the first
    // Diffie-Hellman.
    [[nodiscard]] bool readMessage1(std::vector<uint8_t>& payload, const std::vector<uint8_t>& msg,
                                    const Key32* expected = nullptr);
    [[nodiscard]] bool writeMessage2(std::vector<uint8_t>& out, const Key32& ePriv,
                                     const std::vector<uint8_t>& payload);

    // After message 2. `toResponder` encrypts initiator to responder traffic.
    void split(Secret& toResponder, Secret& toInitiator) const;
    const Key32& remoteStatic() const { return rs_; }
    const Hash64& handshakeHash() const { return h_; }

private:
    IKpsk2(const std::vector<uint8_t>& prologue, const Key32& sPriv, const Key32& sPub,
           const Key32& responderStatic, const Key32& psk);
    void mixHash(const uint8_t* p, std::size_t n);
    void mixKey(const uint8_t* ikm);
    void mixKeyAndHash(const uint8_t* ikm);
    [[nodiscard]] bool mixDh(const Secret& priv, const Key32& pub);
    void mixEphemeral(const Key32& pub);
    void encryptAndHash(std::vector<uint8_t>& out, const std::vector<uint8_t>& plain);
    [[nodiscard]] bool decryptAndHash(std::vector<uint8_t>& plain, const std::vector<uint8_t>& sealed);

    Hash64 ck_{};
    Hash64 h_{};
    Secret k_;
    uint64_t n_ = 0;
    Secret s_;
    Secret e_;
    Secret psk_;
    Key32 sPub_{};
    Key32 rs_{};  // the remote static; the responder learns it from message 1
    Key32 re_{};
};

}  // namespace totem::crypto::noise
