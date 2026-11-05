#pragma once

// Open Drone ID (ASTM F3411 / FAA Remote ID) parser -- a documented, REDUCED subset used by
// the simulator. This is the one Armory parser that consumes attacker-controlled bytes
// (anything in range can broadcast a BLE advert / Wi-Fi beacon), so it is strictly bounds-safe.
//
// Wire format (simulator subset of ASTM F3411 / OpenDroneID). parseOdid() takes a back-to-back
// sequence of fixed 25-byte messages (offsets 0, 25, 50, ...). Byte 0 of each message is the
// header; its high nibble (byte0 >> 4) is the message type. Field offsets follow the real
// opendroneid-core-c layout:
//     0x0  Basic ID : byte 1 = ID-type/UA-type; bytes [2,22) = UAS-ID (ASCII, NUL-padded, trimmed
//                     at the first NUL or 20 bytes). An all-NUL (empty) UAS-ID is NOT a valid Basic ID.
//     0x1  Location : bytes [5,9) = lat_e7 (LE int32), bytes [9,13) = lon_e7 (LE int32); deg * 1e7.
//                     (Bytes 1-4 are status/direction/speed/vert-speed, not parsed in this subset.)
//     else          : skipped (advance 25 bytes, not an error).
//   A trailing partial chunk (< 25 bytes) is ignored; the first message of each type wins. Returns
//   nullopt if neither a Basic ID nor a Location was found (including for an empty payload).
//
// parseOdidServiceData() unwraps the real BLE carrier: a Service-Data AD (16-bit UUID
// kOdidBleServiceUuid = 0xFFFA) whose payload is [app code 0x0D][message counter][message(s)...].
// It validates the app code, strips the 2-byte header, and calls parseOdid on the rest.
//
// This is the one Armory parser that consumes attacker-controlled bytes (anything in range can
// broadcast), so it is strictly bounds-safe.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace totem::armory {

inline constexpr uint16_t kOdidBleServiceUuid = 0xFFFA;  // 16-bit service UUID carrying BLE ODID
inline constexpr uint8_t kOdidAppCode = 0x0D;            // ODID AD application code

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

// Parse a back-to-back 25-byte message sequence (e.g. the Wi-Fi payload, or the messages inside a
// BLE service-data wrapper).
std::optional<OdidMessage> parseOdid(const std::vector<uint8_t>& payload);

// Parse the BLE Service-Data AD payload (UUID 0xFFFA): [0x0D][counter][message(s)...]. Returns
// nullopt if the app code is wrong or the payload is too short.
std::optional<OdidMessage> parseOdidServiceData(const std::vector<uint8_t>& serviceData);

}  // namespace totem::armory
