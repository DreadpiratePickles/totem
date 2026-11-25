#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace totem::capture {

// pcapng writer (draft-ietf-opsawg-pcapng-05), little-endian, one section with one interface:
//   Section Header Block (4.1), Interface Description Block (4.2), then one Enhanced Packet Block (4.3)
//   per packet. The two header blocks are emitted at construction.
//
// Timestamps are microseconds: if_tsresol is absent, which means 10^-6. As in PcapWriter, t_us is the
// capture clock's value, and no if_tsoffset is written.
//
// A non-empty comment is written as opt_comment (3.5). Comments can hold text taken off the air, so each
// byte outside printable ASCII becomes '?' and the text is cut at kMaxCommentBytes.
class PcapngWriter {
public:
    static constexpr size_t kMaxCommentBytes = 256;

    explicit PcapngWriter(uint16_t linktype);

    void append(uint64_t t_us, const std::vector<uint8_t>& packet, std::string_view comment = {});

    const std::vector<uint8_t>& bytes() const { return buf_; }
    size_t recordCount() const { return records_; }

private:
    std::vector<uint8_t> buf_;
    size_t records_ = 0;
};

}  // namespace totem::capture
