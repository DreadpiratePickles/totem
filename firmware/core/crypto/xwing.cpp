#include "core/crypto/xwing.hpp"

#include <algorithm>
#include <iterator>

#include "core/crypto/mlkem768.h"

namespace totem::crypto {

namespace {
constexpr std::size_t kMlKemPublicKeyLen = 1184;
constexpr std::size_t kMlKemCiphertextLen = 1088;
constexpr uint8_t kLabel[6] = {0x5c, 0x2e, 0x2f, 0x2f, 0x5e, 0x5c};  // XWingLabel
}  // namespace

void xwingCombine(Key32& ss, const Key32& ssM, const Key32& ssX, const Key32& ctX, const Key32& pkX) {
    std::array<uint8_t, 4 * 32 + sizeof kLabel> in{};
    auto at = in.begin();
    for (const Key32* part : {&ssM, &ssX, &ctX, &pkX}) at = std::copy(part->begin(), part->end(), at);
    std::copy(std::begin(kLabel), std::end(kLabel), at);
    totem_sha3_256(ss.data(), in.data(), in.size());
    wipe(in);
}

bool xwingEncapsulate(XWingCiphertext& ct, Key32& ss, const std::vector<uint8_t>& pk,
                      IEntropy& entropy) {
    ct.fill(0);
    ss.fill(0);
    if (pk.size() != kXWingPublicKeyLen) return false;

    // eseed = m(32) || ek_X(32), in the draft's EncapsulateDerand order.
    std::array<uint8_t, 64> eseed{};
    if (!entropy.fill(eseed.data(), eseed.size())) {
        wipe(eseed);
        return false;
    }
    Key32 ekX{}, pkX{}, ssM{}, ssX{};
    std::copy_n(eseed.begin() + 32, 32, ekX.begin());
    std::copy_n(pk.begin() + kMlKemPublicKeyLen, 32, pkX.begin());

    const bool ok = x25519SharedChecked(ssX, ekX, pkX) &&
                    totem_mlkem768_encaps(ct.data(), ssM.data(), pk.data(), eseed.data()) == 0;
    if (ok) {
        const Key32 ctX = x25519PublicKey(ekX);
        std::copy(ctX.begin(), ctX.end(), ct.begin() + kMlKemCiphertextLen);
        xwingCombine(ss, ssM, ssX, ctX, pkX);
    } else {
        ct.fill(0);
    }
    wipe(eseed);
    wipe(ekX);
    wipe(ssM);
    wipe(ssX);
    return ok;
}

}  // namespace totem::crypto
