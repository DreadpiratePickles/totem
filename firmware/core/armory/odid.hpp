#pragma once

// Open Drone ID (ASTM F3411 / FAA Remote ID) parser -- a documented, REDUCED subset used by
// the simulator. This is the one Armory parser that consumes attacker-controlled bytes
// (anything in range can broadcast a BLE advert / Wi-Fi beacon), so it is strictly bounds-safe.
//
// Wire format (simulator subset):
//   The payload is a back-to-back sequence of fixed 25-byte messages (a message pack with no
//   pack header), at offsets 0, 25, 50, ... Byte 0 of each message is the header; its high
//   nibble (byte0 >> 4) is the message type:
//     0x0  Basic ID : bytes [1,21) = UAS-ID serial, ASCII, NUL-padded (trimmed at first NUL,
//                     or 20 bytes). An all-NUL (empty) serial is NOT a valid Basic ID.
//     0x1  Location : bytes [1,5) = lat_e7 (little-endian int32), bytes [5,9) = lon_e7
//                     (little-endian int32); degrees * 1e7.
//     else          : skipped (advance 25 bytes, not an error).
//   A trailing partial chunk (< 25 bytes remaining) is ignored. If several messages of the
//   same type appear, the first one wins. Returns nullopt if neither a Basic ID nor a
//   Location was found (including for an empty payload).

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace totem::armory {

struct OdidBasicId {
    std::string serial;  // UAS ID (ASCII, trimmed at NUL)
};
struct OdidLocation {
    int32_t lat_e7;  // degrees * 1e7
    int32_t lon_e7;
};
struct OdidMessage {
    std::optional<OdidBasicId> basic;
    std::optional<OdidLocation> loc;
};

std::optional<OdidMessage> parseOdid(const std::vector<uint8_t>& payload);

}  // namespace totem::armory
