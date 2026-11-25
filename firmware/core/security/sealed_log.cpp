#include "core/security/sealed_log.hpp"

#include <utility>

namespace totem::security {

namespace {

std::array<uint8_t, 32> first32(const crypto::Hash64& h) {
    std::array<uint8_t, 32> o{};
    for (int i = 0; i < 32; ++i) o[i] = h[i];
    return o;
}

// Fixed genesis for the hash chain (label bytes, no NUL terminator).
std::array<uint8_t, 32> genesis() {
    static const char kLabel[] = "TOTEM-sealed-log/v1";
    return first32(crypto::blake2b(std::vector<uint8_t>(kLabel, kLabel + sizeof(kLabel) - 1)));
}

std::array<uint8_t, 32> chainStep(const std::array<uint8_t, 32>& prev,
                                  const std::vector<uint8_t>& blob) {
    std::vector<uint8_t> in(prev.begin(), prev.end());
    in.insert(in.end(), blob.begin(), blob.end());
    return first32(crypto::blake2b(in));
}

void putU32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}

}  // namespace

SealedLog::SealedLog(ISealer& sealer, std::vector<uint8_t> ownerPubKey, size_t maxBytes)
    : sealer_(sealer),
      ownerPubKey_(std::move(ownerPubKey)),
      maxBytes_(maxBytes),
      chainHead_(genesis()) {}

SealedLog::Append SealedLog::append(const std::vector<uint8_t>& plaintext) {
    const size_t left = maxBytes_ - bytes_;  // bytes_ <= maxBytes_ always holds
    SealResult r = sealer_.sealNext(ownerPubKey_, plaintext, left);
    if (r.status == SealResult::Status::Full) return Append::Full;
    if (r.status != SealResult::Status::Ok || r.entries.empty()) return Append::SealFailed;
    size_t cost = 0;
    for (const SealedRecord& e : r.entries) cost += 4 + e.blob.size();
    if (cost > left) {  // the bound does not depend on the sealer honouring its budget
        sealer_.closeSegment();
        return Append::Full;
    }
    bytes_ += cost;
    for (SealedRecord& e : r.entries) {
        chainHead_ = chainStep(chainHead_, e.blob);
        entries_.push_back(std::move(e));
    }
    ++count_;
    return Append::Ok;
}

std::vector<uint8_t> SealedLog::exportBlob() const {
    std::vector<uint8_t> out;
    for (const auto& r : entries_) {
        const uint32_t len = static_cast<uint32_t>(r.blob.size());
        for (int i = 0; i < 4; ++i) {
            out.push_back(static_cast<uint8_t>((len >> (8 * i)) & 0xFF));
        }
        out.insert(out.end(), r.blob.begin(), r.blob.end());
    }
    return out;
}

std::vector<uint8_t> SealedLog::exportSignedBlob(const crypto::Key32& deviceSeed) const {
    std::vector<uint8_t> out;
    static const uint8_t kMagic[4] = {'T', 'S', 'L', '1'};
    out.insert(out.end(), kMagic, kMagic + 4);
    putU32(out, static_cast<uint32_t>(entries_.size()));
    for (const auto& r : entries_) {
        putU32(out, static_cast<uint32_t>(r.blob.size()));
        out.insert(out.end(), r.blob.begin(), r.blob.end());
    }
    out.insert(out.end(), chainHead_.begin(), chainHead_.end());

    // Sign magic(4) || count(4) || chainHead(32): binds the record count and the whole chain.
    std::vector<uint8_t> signedRegion(out.begin(), out.begin() + 8);
    signedRegion.insert(signedRegion.end(), chainHead_.begin(), chainHead_.end());
    const crypto::Sig64 sig = crypto::ed25519Sign(deviceSeed, signedRegion);
    out.insert(out.end(), sig.begin(), sig.end());
    return out;
}

}  // namespace totem::security
