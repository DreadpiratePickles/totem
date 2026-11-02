#include "core/security/sealed_log.hpp"

#include <utility>

namespace totem::security {

SealedLog::SealedLog(ISealer& sealer, std::vector<uint8_t> ownerPubKey)
    : sealer_(sealer), ownerPubKey_(std::move(ownerPubKey)) {}

void SealedLog::append(const std::vector<uint8_t>& plaintext) {
    records_.push_back(sealer_.seal(ownerPubKey_, plaintext));
}

std::vector<uint8_t> SealedLog::exportBlob() const {
    std::vector<uint8_t> out;
    for (const auto& r : records_) {
        const uint32_t len = static_cast<uint32_t>(r.blob.size());
        for (int i = 0; i < 4; ++i) {
            out.push_back(static_cast<uint8_t>((len >> (8 * i)) & 0xFF));
        }
        out.insert(out.end(), r.blob.begin(), r.blob.end());
    }
    return out;
}

}  // namespace totem::security
