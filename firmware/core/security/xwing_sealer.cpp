#include "core/security/xwing_sealer.hpp"

#include <algorithm>
#include <utility>

#include "core/security/real_sealer.hpp"

namespace totem::security {

namespace {

constexpr char kKeyLabel[] = "TOTEM-segment-key/v1";
constexpr std::size_t kKeyLabelLen = sizeof(kKeyLabel) - 1;
constexpr std::size_t kFrame = 4;  // SealedLog's length prefix

// Writes straight into `out`, so a key derived here leaves no copy behind.
void hash32(std::array<uint8_t, 32>& out, const std::vector<uint8_t>& in) {
    crypto::Hash64 h = crypto::blake2b(in);
    std::copy_n(h.begin(), out.size(), out.begin());
    crypto::wipe(h);
}

template <typename C>
void append(std::vector<uint8_t>& out, const C& bytes) {
    out.insert(out.end(), bytes.begin(), bytes.end());
}

void putU32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

}  // namespace

XWingSealer::~XWingSealer() { XWingSealer::closeSegment(); }

SealedRecord XWingSealer::seal(const std::vector<uint8_t>&, const std::vector<uint8_t>&) { return {}; }

void XWingSealer::closeSegment() {
    crypto::wipe(key_);
    open_ = false;
}

bool XWingSealer::beginSegment_(const std::vector<uint8_t>& ownerPubKey, SealedRecord& header) {
    crypto::XWingCiphertext ct{};
    crypto::Key32 ss{};
    if (!crypto::xwingEncapsulate(ct, ss, ownerPubKey, entropy_)) return false;

    header.blob.reserve(kSegmentHeaderLen);
    header.blob = {kAlgXWing, kKindHeader};
    putU32(header.blob, nextSegment_);
    append(header.blob, ct);

    std::vector<uint8_t> keyIn;
    // No reallocation, so no stray copy of `ss`.
    keyIn.reserve(kKeyLabelLen + ss.size() + header.blob.size() + ownerPubKey.size());
    keyIn.insert(keyIn.end(), kKeyLabel, kKeyLabel + kKeyLabelLen);
    append(keyIn, ss);
    append(keyIn, header.blob);
    append(keyIn, ownerPubKey);
    hash32(key_, keyIn);
    crypto::wipe(keyIn);
    crypto::wipe(ss);

    hash32(headerHash_, header.blob);
    ++nextSegment_;
    nextIndex_ = 0;
    open_ = true;
    return true;
}

SealResult XWingSealer::sealNext(const std::vector<uint8_t>& ownerPubKey,
                                 const std::vector<uint8_t>& plaintext, std::size_t budget) {
    SealResult out;
    if (ownerPubKey.size() != crypto::kXWingPublicKeyLen) {
        closeSegment();
        return out;
    }
    std::array<uint8_t, 32> ownerHash{};
    hash32(ownerHash, ownerPubKey);
    if (open_ && ownerHash != ownerHash_) closeSegment();

    // Decided before any sealing: a refused record spends no entropy and no counter value.
    const std::size_t fixed =
        kFrame + kRecordOverhead + (open_ ? 0 : kFrame + kSegmentHeaderLen);
    if (budget < fixed || budget - fixed < plaintext.size()) {
        out.status = SealResult::Status::Full;
        return out;
    }

    if (!open_) {
        SealedRecord header;
        if (!beginSegment_(ownerPubKey, header)) return out;
        ownerHash_ = ownerHash;
        out.entries.push_back(std::move(header));
    }

    const uint32_t index = nextIndex_++;
    crypto::Nonce24 nonce{};
    for (std::size_t i = 0; i < 4; ++i) nonce[i] = static_cast<uint8_t>(index >> (8 * i));
    std::vector<uint8_t> ad{kAlgXWing, kKindRecord};
    putU32(ad, index);
    append(ad, headerHash_);

    std::vector<uint8_t> cipher;
    crypto::Mac16 mac{};
    crypto::aeadLock(cipher, mac, key_, nonce, ad, plaintext);
    if (nextIndex_ == kMaxRecordsPerSegment) closeSegment();

    SealedRecord rec;
    rec.blob.reserve(kRecordOverhead + cipher.size());
    rec.blob = {kAlgXWing, kKindRecord};
    append(rec.blob, mac);
    append(rec.blob, cipher);
    out.entries.push_back(std::move(rec));
    out.status = SealResult::Status::Ok;
    return out;
}

std::unique_ptr<ISealer> sealerForOwnerKey(const std::vector<uint8_t>& ownerPubKey,
                                           crypto::IEntropy& entropy) {
    if (ownerPubKey.size() == crypto::kXWingPublicKeyLen)
        return std::make_unique<XWingSealer>(entropy);
    return std::make_unique<RealSealer>(entropy);
}

}  // namespace totem::security
