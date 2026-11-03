#pragma once

// BLE LE-LL pseudo-header framer (pcap linktype 256, LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR).
// Fixed 10-byte header, little-endian, followed by the BLE LL packet bytes.
//
//   [0]      RF channel         u8   RF channel index 0..39 (0 = 2402 MHz, step 2 MHz).
//                                    Adv channels are mapped: 37 -> 0, 38 -> 12, 39 -> 39.
//                                    Any other value is passed through unchanged.
//   [1]      signal power       s8   = frame.rssi (dBm)
//   [2]      noise power        s8   = 0
//   [3]      AA offenses        u8   = 0
//   [4..8)   reference AA       u32  = 0x8E89BED6 (advertising access address; bytes D6 BE 89 8E)
//   [8..10)  flags              u16  = 0 (no validity bits set; sim slice)
// The original frame.bytes follow at offset 10.
//
// Hardware-phase concerns (not done here): flags validity bits (signal/noise valid, AA checked,
// CRC checked, PDU type), and the real access address for data-channel packets.

#include <cstdint>
#include <vector>

#include "core/capture/captured_frame.hpp"

namespace totem::capture {

// 10-byte PHDR followed by exactly frame.bytes. Safe for any frame size, including empty.
std::vector<uint8_t> wrapBleLlPhdr(const CapturedFrame& frame);

}  // namespace totem::capture
