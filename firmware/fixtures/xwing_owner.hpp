#pragma once

// OFF-DEVICE ONLY. The owner's side of X-Wing for tests and fixture export. Never include from core/.

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "core/crypto/primitives.hpp"
#include "core/crypto/xwing.hpp"
#include "fixtures/mlkem768_owner.h"

namespace totem::fixtures {

class XWingOwner {
public:
    explicit XWingOwner(const crypto::Key32& seed) : pk_(crypto::kXWingPublicKeyLen) {
        std::array<uint8_t, 96> expanded{};
        totem_owner_shake256(expanded.data(), expanded.size(), seed.data(), seed.size());
        ok_ = totem_owner_mlkem768_keypair(pk_.data(), skM_.data(), expanded.data()) == 0;
        std::copy_n(expanded.begin() + 64, 32, skX_.begin());
        pkX_ = crypto::x25519PublicKey(skX_);
        std::copy(pkX_.begin(), pkX_.end(), pk_.begin() + 1184);
    }

    bool ok() const { return ok_; }
    const std::vector<uint8_t>& publicKey() const { return pk_; }

    crypto::Key32 decapsulate(const crypto::XWingCiphertext& ct) const {
        crypto::Key32 ss{}, ssM{}, ctX{};
        if (totem_owner_mlkem768_decaps(ssM.data(), ct.data(), skM_.data()) != 0) return {};
        std::copy_n(ct.begin() + 1088, 32, ctX.begin());
        crypto::xwingCombine(ss, ssM, crypto::x25519Shared(skX_, ctX), ctX, pkX_);
        return ss;
    }

private:
    std::vector<uint8_t> pk_;
    std::array<uint8_t, 2400> skM_{};
    crypto::Key32 skX_{}, pkX_{};
    bool ok_ = false;
};

inline crypto::Key32 xwingOwnerSeed() {
    crypto::Key32 k{};
    k.fill(0x44);
    return k;
}

}  // namespace totem::fixtures
