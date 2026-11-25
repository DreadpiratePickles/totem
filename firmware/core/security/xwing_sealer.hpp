#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "core/crypto/entropy.hpp"
#include "core/crypto/primitives.hpp"
#include "core/crypto/xwing.hpp"
#include "core/security/sealer.hpp"

namespace totem::security {

// Hybrid post-quantum ISealer, algorithm 0x02. One X-Wing encapsulation to the owner's 1216-byte
// PUBLIC key opens a segment; each record in it is sealed under the segment key. There is no open():
// the ephemeral half of the encapsulation is wiped at once and the device has no decapsulation code.
//
// Log entries (all integers little-endian), each stored and chained like any other sealed blob:
//   segment header  0x02 || 0x01 || u32 segment || ct(1120)        kSegmentHeaderLen bytes
//   record          0x02 || 0x02 || mac(16) || ciphertext          kRecordOverhead + N bytes
// A record belongs to the last header before it; its index is its position after that header.
//   key   = BLAKE2b("TOTEM-segment-key/v1" || ss || header || ownerPub)[0:32],  ss from X-Wing
//   nonce = u32 index || 20 zero bytes                             (XChaCha20-Poly1305)
//   ad    = 0x02 || 0x02 || u32 index || BLAKE2b(header)[0:32]
// The key is fresh per segment, so a counter nonce never repeats under one key. It lives only in this
// object and is wiped when the segment closes: after kMaxRecordsPerSegment records, on closeSegment(),
// on a change of owner key, on any failure, and on destruction.
//
// One sealer serves one log: records follow the header this sealer last produced.
class XWingSealer final : public ISealer {
public:
    static constexpr uint8_t kAlgXWing = 0x02;
    static constexpr uint8_t kKindHeader = 0x01;
    static constexpr uint8_t kKindRecord = 0x02;
    static constexpr std::size_t kSegmentHeaderLen = 2 + 4 + crypto::kXWingCiphertextLen;
    static constexpr std::size_t kRecordOverhead = 2 + 16;
    static constexpr uint32_t kMaxRecordsPerSegment = 64;

    // `entropy` must outlive the sealer.
    explicit XWingSealer(crypto::IEntropy& entropy) : entropy_(entropy) {}
    ~XWingSealer() override;
    XWingSealer(const XWingSealer&) = delete;
    XWingSealer& operator=(const XWingSealer&) = delete;

    // Always empty: a 0x02 record means nothing without its segment header. Use sealNext().
    SealedRecord seal(const std::vector<uint8_t>& ownerPubKey,
                      const std::vector<uint8_t>& plaintext) override;
    // [header,] record. A record that does not fit `budget` changes nothing.
    SealResult sealNext(const std::vector<uint8_t>& ownerPubKey, const std::vector<uint8_t>& plaintext,
                        std::size_t budget) override;
    void closeSegment() override;

private:
    bool beginSegment_(const std::vector<uint8_t>& ownerPubKey, SealedRecord& header);

    crypto::IEntropy& entropy_;
    crypto::Key32 key_{};                    // zero unless open_
    std::array<uint8_t, 32> headerHash_{};   // BLAKE2b(header)[0:32] of the open segment
    std::array<uint8_t, 32> ownerHash_{};    // BLAKE2b(ownerPub)[0:32] of the open segment
    uint32_t nextSegment_ = 0;
    uint32_t nextIndex_ = 0;
    bool open_ = false;
};

// The owner key chooses the profile: 1216 bytes -> XWingSealer (0x02), otherwise RealSealer (0x01),
// which refuses everything but 32 bytes.
std::unique_ptr<ISealer> sealerForOwnerKey(const std::vector<uint8_t>& ownerPubKey,
                                           crypto::IEntropy& entropy);

}  // namespace totem::security
