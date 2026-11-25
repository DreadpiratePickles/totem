#pragma once

// TEST AND DEMO ONLY. Reproducible bytes and identities. Never include from core/.

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/crypto/entropy.hpp"
#include "core/crypto/primitives.hpp"
#include "core/mesh/identity.hpp"

namespace totem::fixtures {

class SeededEntropy final : public crypto::IEntropy {
public:
    explicit SeededEntropy(uint64_t seed) : seed_(seed) {}
    bool fill(uint8_t* out, std::size_t n) override {
        for (std::size_t done = 0; done < n;) {
            std::vector<uint8_t> in;
            for (int i = 0; i < 8; ++i) in.push_back(static_cast<uint8_t>(seed_ >> (8 * i)));
            for (int i = 0; i < 8; ++i) in.push_back(static_cast<uint8_t>(counter_ >> (8 * i)));
            ++counter_;
            const crypto::Hash64 h = crypto::blake2b(in);
            for (std::size_t i = 0; i < h.size() && done < n; ++i) out[done++] = h[i];
        }
        return true;
    }

private:
    uint64_t seed_;
    uint64_t counter_ = 0;
};

// Models a TRNG that is not ready.
class FailingEntropy final : public crypto::IEntropy {
public:
    bool fill(uint8_t*, std::size_t) override { return false; }
};

inline mesh::Identity identity(uint64_t seed) {
    SeededEntropy e(seed);
    return *mesh::Identity::generate(e);
}

inline crypto::Key32 ownerSecret() {
    crypto::Key32 k{};
    k.fill(0x33);
    return k;
}
inline crypto::Key32 ownerPublic() { return crypto::x25519PublicKey(ownerSecret()); }

}  // namespace totem::fixtures
