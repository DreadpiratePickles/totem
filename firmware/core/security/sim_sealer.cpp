#include "core/security/sim_sealer.hpp"

namespace totem::security {

// NOT SECURE. See sim_sealer.hpp. Toy transform for data-flow testing only.
SealedRecord SimSealer::seal(const std::vector<uint8_t>& ownerPubKey,
                             const std::vector<uint8_t>& plaintext) {
    // Toy seed: FNV-1a-style fold of the (public) key bytes. Empty key -> fixed seed.
    uint32_t state = 2166136261u;
    for (uint8_t b : ownerPubKey) {
        state = (state ^ b) * 16777619u;
    }

    SealedRecord rec;
    const uint32_t len = static_cast<uint32_t>(plaintext.size());
    rec.blob.reserve(4 + plaintext.size());
    for (int i = 0; i < 4; ++i) {
        rec.blob.push_back(static_cast<uint8_t>((len >> (8 * i)) & 0xFF));
    }
    for (uint8_t p : plaintext) {
        state = state * 1664525u + 1013904223u;  // LCG step
        const uint8_t ks = static_cast<uint8_t>((state >> 24) | 1u);  // non-zero
        rec.blob.push_back(static_cast<uint8_t>(p ^ ks));
    }
    return rec;
}

}  // namespace totem::security
