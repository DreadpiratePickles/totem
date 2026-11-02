#include "core/mesh/wire.hpp"

namespace totem::mesh {

namespace {

constexpr size_t kHeaderSize = 1 + 1 + 8 + 6 + 6 + 8 + 2;  // 32

void putU64(std::vector<uint8_t>& out, uint64_t v) {
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xFF));
}

void putU16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

// Callers guarantee p[0..7] is in range (header length checked up front).
uint64_t getU64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<uint64_t>(p[i]) << (8 * i);
    return v;
}

}  // namespace

std::vector<uint8_t> encode(const Frame& f) {
    if (f.body.size() > kMaxBody) return {};
    std::vector<uint8_t> out;
    out.reserve(kHeaderSize + f.body.size());
    out.push_back(f.version);
    out.push_back(static_cast<uint8_t>(f.type));
    putU64(out, f.id);
    out.insert(out.end(), f.from.begin(), f.from.end());
    out.insert(out.end(), f.to.begin(), f.to.end());
    putU64(out, f.ts);
    putU16(out, static_cast<uint16_t>(f.body.size()));
    for (char c : f.body) out.push_back(static_cast<uint8_t>(c));
    return out;
}

std::optional<Frame> decode(const std::vector<uint8_t>& bytes) {
    if (bytes.size() < kHeaderSize) return std::nullopt;
    const uint8_t* p = bytes.data();

    if (p[0] != kCurrentVersion) return std::nullopt;
    if (p[1] != static_cast<uint8_t>(FrameType::Text) &&
        p[1] != static_cast<uint8_t>(FrameType::Ack)) {
        return std::nullopt;
    }

    Frame f{};
    f.version = p[0];
    f.type = static_cast<FrameType>(p[1]);
    f.id = getU64(p + 2);
    for (size_t i = 0; i < f.from.size(); ++i) f.from[i] = p[10 + i];
    for (size_t i = 0; i < f.to.size(); ++i) f.to[i] = p[16 + i];
    f.ts = getU64(p + 22);

    const size_t len = static_cast<size_t>(p[30]) | (static_cast<size_t>(p[31]) << 8);
    if (len > kMaxBody) return std::nullopt;
    if (len > bytes.size() - kHeaderSize) return std::nullopt;  // size() >= kHeaderSize here

    f.body.assign(reinterpret_cast<const char*>(p + kHeaderSize), len);
    return f;
}

}  // namespace totem::mesh
