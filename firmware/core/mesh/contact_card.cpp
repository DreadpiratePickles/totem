#include "core/mesh/contact_card.hpp"

#include <algorithm>

namespace totem::mesh {

namespace {

// MB | ME | SR | TNF=0x04 (external): one self-contained short record, no chunking, no ID field.
constexpr uint8_t kHeader = 0x80 | 0x40 | 0x10 | 0x04;

constexpr char kType[] = "totem.dev:contact";
constexpr size_t kTypeLen = sizeof(kType) - 1;  // 17

constexpr size_t kRecordPrefix = 1 + 1 + 1;  // header, type_len, payload_len
constexpr size_t kFixedPayload = 1 + 32 + 6 + 1;  // version, pub, id, name_len  (40)

}  // namespace

std::vector<uint8_t> encodeCard(const PublicKey& pub, const PeerId& id, const std::string& name) {
    if (name.size() > kMaxCardName) return {};
    const size_t payloadLen = kFixedPayload + name.size();  // <= 255 by the check above

    std::vector<uint8_t> out;
    out.reserve(kRecordPrefix + kTypeLen + payloadLen);
    out.push_back(kHeader);
    out.push_back(static_cast<uint8_t>(kTypeLen));
    out.push_back(static_cast<uint8_t>(payloadLen));
    for (size_t i = 0; i < kTypeLen; ++i) out.push_back(static_cast<uint8_t>(kType[i]));
    out.push_back(kCardVersion);
    out.insert(out.end(), pub.begin(), pub.end());
    out.insert(out.end(), id.begin(), id.end());
    out.push_back(static_cast<uint8_t>(name.size()));
    for (char c : name) out.push_back(static_cast<uint8_t>(c));
    return out;
}

std::optional<Contact> decodeCard(const std::vector<uint8_t>& bytes) {
    // One up-front size check: everything below indexes within the smallest valid card.
    constexpr size_t kMinSize = kRecordPrefix + kTypeLen + kFixedPayload;
    if (bytes.size() < kMinSize) return std::nullopt;
    const uint8_t* p = bytes.data();

    if (p[0] != kHeader) return std::nullopt;
    if (p[1] != kTypeLen) return std::nullopt;

    const size_t payloadLen = p[2];
    if (payloadLen < kFixedPayload) return std::nullopt;
    // Exactly one record: the buffer is the prefix + type + payload, nothing more, nothing less.
    if (bytes.size() != kRecordPrefix + kTypeLen + payloadLen) return std::nullopt;

    if (!std::equal(p + kRecordPrefix, p + kRecordPrefix + kTypeLen, kType)) return std::nullopt;

    const uint8_t* q = p + kRecordPrefix + kTypeLen;  // payload start; payloadLen bytes valid
    if (q[0] != kCardVersion) return std::nullopt;

    Contact c;
    std::copy(q + 1, q + 1 + c.pub.size(), c.pub.begin());
    std::copy(q + 33, q + 33 + c.id.size(), c.id.begin());

    const size_t nameLen = q[39];
    if (nameLen != payloadLen - kFixedPayload) return std::nullopt;  // over-long or stray bytes
    if (nameLen > kMaxCardName) return std::nullopt;

    // A card may not bind a PeerId to a key it does not derive from.
    if (c.id != peerIdOf(c.pub)) return std::nullopt;

    c.name.assign(reinterpret_cast<const char*>(q + kFixedPayload), nameLen);
    c.trust = Trust::Unverified;
    return c;
}

}  // namespace totem::mesh
