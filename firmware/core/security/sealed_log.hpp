#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/security/sealer.hpp"

namespace totem::security {

// Append-only sealed life-log. The device holds only the owner's PUBLIC key, seals
// each record on append, and retains ONLY the sealed bytes (never the plaintext).
// It can export the sealed records but has NO read/open/decrypt path: reading
// history requires the owner's private key, which never exists on-device.
class SealedLog {
public:
    SealedLog(ISealer& sealer, std::vector<uint8_t> ownerPubKey);

    // Seal and store. Retains no plaintext.
    void append(const std::vector<uint8_t>& plaintext);
    size_t count() const { return records_.size(); }

    // Concatenated sealed records, each framed as u32-LE length || sealed blob,
    // so they are separable off-device.
    std::vector<uint8_t> exportBlob() const;

private:
    ISealer& sealer_;
    std::vector<uint8_t> ownerPubKey_;
    std::vector<SealedRecord> records_;
};

}  // namespace totem::security
