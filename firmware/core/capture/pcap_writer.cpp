#include "core/capture/pcap_writer.hpp"

namespace totem::capture {

namespace {

void putU16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void putU32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

constexpr uint32_t kMagic = 0xA1B2C3D4;
constexpr uint16_t kVersionMajor = 2;
constexpr uint16_t kVersionMinor = 4;
constexpr uint32_t kSnaplen = 65535;
constexpr uint64_t kUsPerSec = 1000000;

}  // namespace

PcapWriter::PcapWriter(uint32_t linktype) {
    buf_.reserve(24);
    putU32(buf_, kMagic);
    putU16(buf_, kVersionMajor);
    putU16(buf_, kVersionMinor);
    putU32(buf_, 0);  // thiszone (i32 = 0)
    putU32(buf_, 0);  // sigfigs
    putU32(buf_, kSnaplen);
    putU32(buf_, linktype);
}

void PcapWriter::append(uint64_t t_us, const std::vector<uint8_t>& packet) {
    const auto len = static_cast<uint32_t>(packet.size());
    putU32(buf_, static_cast<uint32_t>(t_us / kUsPerSec));  // ts_sec
    putU32(buf_, static_cast<uint32_t>(t_us % kUsPerSec));  // ts_usec
    putU32(buf_, len);                                      // incl_len
    putU32(buf_, len);                                      // orig_len
    buf_.insert(buf_.end(), packet.begin(), packet.end());
    ++records_;
}

}  // namespace totem::capture
