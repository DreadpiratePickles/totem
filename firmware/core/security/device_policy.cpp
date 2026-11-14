#include "core/security/device_policy.hpp"

#include <cstring>

namespace totem::security {
namespace {

void putU32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}

uint32_t getU32(const uint8_t* p) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= static_cast<uint32_t>(p[i]) << (8 * i);
    return v;
}

}  // namespace

std::vector<uint8_t> signOta(const OtaImage& image, const crypto::Key32& seed) {
    std::vector<uint8_t> out;
    out.insert(out.end(), kOtaMagic, kOtaMagic + 4);
    putU32(out, image.version);
    putU32(out, static_cast<uint32_t>(image.payload.size()));
    out.insert(out.end(), image.payload.begin(), image.payload.end());
    const crypto::Sig64 sig = crypto::ed25519Sign(seed, out);
    out.insert(out.end(), sig.begin(), sig.end());
    return out;
}

OtaProblem verifyOta(const std::vector<uint8_t>& bytes, const crypto::Key32& pub, uint32_t minVersionExclusive) {
    constexpr size_t kHead = 12;
    constexpr size_t kSig = 64;
    if (bytes.size() < kHead + kSig) return OtaProblem::Truncated;
    if (std::memcmp(bytes.data(), kOtaMagic, 4) != 0) return OtaProblem::BadMagic;
    const uint32_t version = getU32(bytes.data() + 4);
    const uint32_t len = getU32(bytes.data() + 8);
    if (bytes.size() != kHead + len + kSig) return OtaProblem::Truncated;
    const std::vector<uint8_t> signedPart(bytes.begin(), bytes.end() - static_cast<std::ptrdiff_t>(kSig));
    crypto::Sig64 sig{};
    std::memcpy(sig.data(), bytes.data() + kHead + len, kSig);
    if (!crypto::ed25519Check(pub, sig, signedPart)) return OtaProblem::BadSignature;
    if (version <= minVersionExclusive) return OtaProblem::Rollback;
    return OtaProblem::Ok;
}

}  // namespace totem::security
