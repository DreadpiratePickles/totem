#pragma once

// Open Drone ID (ASTM F3411 / FAA Remote ID) parser -- a documented, REDUCED subset used by
// the simulator. This is the one Armory parser that consumes attacker-controlled bytes
// (anything in range can broadcast a BLE advert / Wi-Fi beacon), so it is strictly bounds-safe.
//
// Field offsets and the pack rules follow opendroneid-core-c (libopendroneid/opendroneid.h, opendroneid.c,
// wifi.c). Every message is 25 bytes; byte 0's high nibble (byte0 >> 4) is the message type:
//     0x0  Basic ID : byte 1 = ID-type/UA-type; bytes [2,22) = UAS-ID (ASCII, NUL-padded, trimmed
//                     at the first NUL or 20 bytes). An all-NUL (empty) UAS-ID is NOT a valid Basic ID.
//     0x1  Location : bytes [5,9) = lat_e7 (LE int32), bytes [9,13) = lon_e7 (LE int32); deg * 1e7.
//                     (Bytes 1-4 are status/direction/speed/vert-speed, not parsed in this subset.)
//     0x2..0xE      : skipped.
//     0xF  Message Pack : byte 1 = single message size, must be 25; byte 2 = message count, 1..9;
//                     then count * 25 bytes. A wrong size, a count outside 1..9, a truncated pack, or
//                     any inner type above 0x5 (a nested pack, a reserved type) rejects the whole pack.
//
// parseOdid() takes either one pack (bytes after it are ignored) or a back-to-back sequence of plain
// messages. In a sequence a trailing partial chunk (< 25 bytes) is ignored and a pack header ends the
// parse. The first message of each type wins. Returns nullopt if neither a Basic ID nor a Location
// was found (including for an empty payload).
//
// Carriers. Both hold a pack on real links; BLE 4 holds one plain message:
//   BLE    : Service-Data AD, 16-bit UUID 0xFFFA: [app code 0x0D][message counter][pack or message].
//   Wi-Fi  : Beacon vendor-specific element (id 221) body: [FA 0B BC][0x0D][message counter][pack].
// The Wi-Fi NAN action-frame carrier is not parsed: WifiFrame does not carry the action body.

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

// Parse the messages inside a carrier: one Message Pack, or a back-to-back message sequence.
std::optional<OdidMessage> parseOdid(const std::vector<uint8_t>& payload);

// Parse the BLE Service-Data AD payload (UUID 0xFFFA): [0x0D][counter][message(s)...]. Returns
// nullopt if the app code is wrong or the payload is too short.
std::optional<OdidMessage> parseOdidServiceData(const std::vector<uint8_t>& serviceData);

// Parse a Wi-Fi vendor-specific element body (starting at the OUI, without the id/length bytes).
// Returns nullopt for any other vendor's element.
std::optional<OdidMessage> parseOdidWifiVendorIe(const std::vector<uint8_t>& ie);

}  // namespace totem::armory
