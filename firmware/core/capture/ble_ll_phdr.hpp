#pragma once

// BLE LE-LL pseudo-header framer (pcap linktype 256, LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR).
// Fixed 10-byte header, little-endian, followed by the full LE packet (AA || PDU || CRC).
//
//   [0]      RF channel         u8   RF channel index 0..39 (0 = 2402 MHz, step 2 MHz).
//                                    Adv channels are mapped: 37 -> 0, 38 -> 12, 39 -> 39.
//                                    Any other value is passed through unchanged.
//   [1]      signal power       s8   = frame.rssi (dBm)
//   [2]      noise power        s8   = 0
//   [3]      AA offenses        u8   = 0
//   [4..8)   reference AA       u32  = 0x8E89BED6 (advertising access address; bytes D6 BE 89 8E)
//   [8..10)  flags              u16  = dewhitened | signal-power-valid | reference-AA-valid
// Then the LE packet: the 4-byte Access Address (D6 BE 89 8E), frame.bytes (the LL PDU), and a
// 3-byte CRC-24. A linktype-256 decoder expects exactly this; emitting the bare PDU (as this once
// did) made it read the PDU's first 4 bytes as the AA and its last 3 as the CRC, misaligning every
// field.
//
// Honesty: the CRC is computed with the standard algorithm (bleAdvCrc24) so the frame is
// well-formed, but the flags do NOT set the CRC-checked / CRC-valid bits -- we have no captured
// hardware to validate the CRC bit-ordering against, so we frame it but do not assert it.
// Hardware-phase concerns still open: the real access address for data-channel packets, and
// setting the CRC-valid bit once validated.

#include <cstdint>
#include <vector>

#include "core/capture/captured_frame.hpp"

namespace totem::capture {

// 10-byte PHDR, then the LE packet (AA || frame.bytes || CRC-24). Safe for any frame size.
std::vector<uint8_t> wrapBleLlPhdr(const CapturedFrame& frame);

// BLE advertising-channel CRC-24 over the LL PDU (CRCInit 0x555555). Exposed for testing.
uint32_t bleAdvCrc24(const std::vector<uint8_t>& pdu);

}  // namespace totem::capture
