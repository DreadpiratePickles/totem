#pragma once

#include <cstdint>
#include <vector>

namespace totem::security {

// Opaque sealed telemetry record. The device cannot open it: only the owner's
// private key (held off-device) can. There is no accessor that yields plaintext.
struct SealedRecord {
    std::vector<uint8_t> blob;
};

// Seal-only interface. The device seals to the owner's PUBLIC key.
// DELIBERATELY there is NO open()/decrypt()/unseal(): the device holds no private
// key and must never be able to read its own history back. Do not add one.
struct ISealer {
    // An empty blob means the record could not be sealed and must not be stored.
    virtual SealedRecord seal(const std::vector<uint8_t>& ownerPubKey,
                              const std::vector<uint8_t>& plaintext) = 0;
    virtual ~ISealer() = default;
};

}  // namespace totem::security
