#pragma once

// Minimal-but-valid radiotap framer for Wi-Fi captures (pcap linktype 127,
// LINKTYPE_IEEE802_11_RADIOTAP). All multi-byte fields are little-endian.
//
// Emitted header layout (offsets from start of the radiotap header; length = 15 bytes):
//   [0]      it_version  u8   = 0
//   [1]      it_pad      u8   = 0
//   [2..4)   it_len      u16  = 15 (total radiotap header length, excludes the 802.11 frame)
//   [4..8)   it_present  u32  = 0x2A  (bit1 Flags | bit3 Channel | bit5 dBm Antenna Signal)
//   [8]      Flags       u8   = 0
//   [9]      (pad)       u8   = 0   Channel is 2-byte aligned relative to header start;
//                                    offset 9 is odd, so one pad byte precedes it
//   [10..12) Channel freq u16 = MHz; 2407 + channel*5 (ch 14 -> 2484)
//   [12..14) Channel flags u16 = 0
//   [14]     dBm Antenna Signal s8 = frame.rssi
// The original frame.bytes follow immediately at offset 15 (== it_len).
//
// Hardware-phase concerns (not done here): FCS flag, channel flags (2 GHz/CCK/OFDM), more fields.

#include <cstdint>
#include <vector>

#include "core/capture/captured_frame.hpp"

namespace totem::capture {

// radiotap header followed by exactly frame.bytes. Safe for any frame size, including empty.
std::vector<uint8_t> wrapRadiotap(const CapturedFrame& frame);

}  // namespace totem::capture
