#include "core/capture/pcapng_writer.hpp"

#include <algorithm>
#include <cstddef>

namespace totem::capture {

namespace {

void putU16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void putU32(std::vector<uint8_t>& out, uint32_t v) {
    putU16(out, static_cast<uint16_t>(v & 0xFFFF));
    putU16(out, static_cast<uint16_t>((v >> 16) & 0xFFFF));
}

constexpr uint32_t kTypeShb = 0x0A0D0D0A;
constexpr uint32_t kTypeIdb = 0x00000001;
constexpr uint32_t kTypeEpb = 0x00000006;
constexpr uint32_t kByteOrderMagic = 0x1A2B3C4D;
constexpr uint32_t kShbLen = 28;
constexpr uint32_t kIdbLen = 20;
constexpr uint32_t kEpbFixedLen = 32;  // everything but the packet data and the options
constexpr uint32_t kSnaplen = 65535;   // as PcapWriter; 0 ("no limit") is rejected by Apple's tcpdump
constexpr uint16_t kOptEnd = 0;
constexpr uint16_t kOptComment = 1;
constexpr uint32_t kOptOverhead = 8;  // opt_comment header + opt_endofopt

constexpr size_t pad4(size_t n) { return (4 - n % 4) % 4; }

}  // namespace

PcapngWriter::PcapngWriter(uint16_t linktype) {
    buf_.reserve(kShbLen + kIdbLen);
    putU32(buf_, kTypeShb);
    putU32(buf_, kShbLen);
    putU32(buf_, kByteOrderMagic);
    putU16(buf_, 1);  // major version
    putU16(buf_, 0);  // minor version
    putU32(buf_, 0xFFFFFFFF);  // section length -1: not specified
    putU32(buf_, 0xFFFFFFFF);
    putU32(buf_, kShbLen);

    putU32(buf_, kTypeIdb);
    putU32(buf_, kIdbLen);
    putU16(buf_, linktype);
    putU16(buf_, 0);  // reserved
    putU32(buf_, kSnaplen);
    putU32(buf_, kIdbLen);
}

void PcapngWriter::append(uint64_t t_us, const std::vector<uint8_t>& packet, std::string_view comment) {
    comment = comment.substr(0, std::min(comment.size(), kMaxCommentBytes));
    const size_t options = comment.empty() ? 0 : kOptOverhead + comment.size() + pad4(comment.size());
    const size_t cap = std::min<size_t>(packet.size(), kSnaplen);
    const auto total = static_cast<uint32_t>(kEpbFixedLen + cap + pad4(cap) + options);

    putU32(buf_, kTypeEpb);
    putU32(buf_, total);
    putU32(buf_, 0);  // interface id
    putU32(buf_, static_cast<uint32_t>(t_us >> 32));
    putU32(buf_, static_cast<uint32_t>(t_us & 0xFFFFFFFF));
    putU32(buf_, static_cast<uint32_t>(cap));            // captured
    putU32(buf_, static_cast<uint32_t>(packet.size()));  // original
    buf_.insert(buf_.end(), packet.begin(), packet.begin() + static_cast<std::ptrdiff_t>(cap));
    buf_.insert(buf_.end(), pad4(cap), 0);
    if (!comment.empty()) {
        putU16(buf_, kOptComment);
        putU16(buf_, static_cast<uint16_t>(comment.size()));
        for (char c : comment) buf_.push_back(c >= 0x20 && c <= 0x7E ? static_cast<uint8_t>(c) : '?');
        buf_.insert(buf_.end(), pad4(comment.size()), 0);
        putU16(buf_, kOptEnd);
        putU16(buf_, 0);
    }
    putU32(buf_, total);
    ++records_;
}

}  // namespace totem::capture
