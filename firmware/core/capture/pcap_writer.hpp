#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace totem::capture {

inline constexpr uint32_t kLinktypeRadiotap = 127;   // LINKTYPE_IEEE802_11_RADIOTAP
inline constexpr uint32_t kLinktypeBleLlPhdr = 256;  // LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR

// Classic libpcap writer. All multi-byte fields are little-endian (magic
// 0xA1B2C3D4 written as D4 C3 B2 A1), assembled byte-by-byte.
//
// The 24-byte global header is emitted at construction, so bytes() always
// starts with it. Each record is a 16-byte header (ts_sec, ts_usec, incl_len,
// orig_len) followed by the packet bytes; incl_len == orig_len == size.
class PcapWriter {
public:
    explicit PcapWriter(uint32_t linktype);

    // t_us: capture timestamp in microseconds (split into sec / usec).
    void append(uint64_t t_us, const std::vector<uint8_t>& packet);

    const std::vector<uint8_t>& bytes() const { return buf_; }
    size_t recordCount() const { return records_; }

private:
    std::vector<uint8_t> buf_;
    size_t records_ = 0;
};

}  // namespace totem::capture
