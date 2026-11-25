#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/crypto/primitives.hpp"
#include "core/security/sealer.hpp"

namespace totem::security {

// Append-only sealed life-log. The device holds only the owner's PUBLIC key, seals
// each record on append, and retains ONLY the sealed bytes (never the plaintext).
// It can export the sealed records but has NO read/open/decrypt path: reading
// history requires the owner's private key, which never exists on-device.
class SealedLog {
public:
    enum class Append : uint8_t { Ok, Full, SealFailed };
    // Cap on the sealed bytes held in RAM, counting the 4-byte export frame of each entry.
    static constexpr size_t kDefaultMaxBytes = 256 * 1024;

    SealedLog(ISealer& sealer, std::vector<uint8_t> ownerPubKey, size_t maxBytes = kDefaultMaxBytes);

    // Seal and store. Retains no plaintext. Anything but Ok leaves the log and its chain untouched.
    // Full refuses instead of evicting: dropping an old record would break the hash chain.
    Append append(const std::vector<uint8_t>& plaintext);
    // Records, not counting segment headers.
    size_t count() const { return count_; }
    // Ends the open segment, if the profile has one; the next append starts another.
    void closeSegment() { sealer_.closeSegment(); }

    // Concatenated sealed entries (records and, in algorithm 0x02, segment headers), each framed as
    // u32-LE length || sealed blob, so they are separable off-device.
    std::vector<uint8_t> exportBlob() const;

    // Authenticated export: "TSL1" || u32 entry count || [u32 len || sealed blob]* ||
    // chainHead(32) || Ed25519 sig(64). The chain is H_i = BLAKE2b(H_{i-1} || blob_i)
    // from a fixed genesis; the device signs (magic || count || chainHead) with its Ed25519
    // key (deviceSeed). An off-device verifier holding the device PUBLIC key recomputes the
    // chain and checks the signature, so tampering, reordering, and truncation are all
    // detectable. This adds authentication/integrity only -- the device still never decrypts.
    std::vector<uint8_t> exportSignedBlob(const crypto::Key32& deviceSeed) const;

private:
    ISealer& sealer_;
    std::vector<uint8_t> ownerPubKey_;
    std::vector<SealedRecord> entries_;
    size_t count_ = 0;
    size_t maxBytes_;
    size_t bytes_ = 0;
    std::array<uint8_t, 32> chainHead_{};  // running H_i over the sealed blobs
};

}  // namespace totem::security
