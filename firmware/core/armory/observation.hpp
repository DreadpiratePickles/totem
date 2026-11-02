#pragma once

// Armory observation vocabulary: pure value types describing what the passive RF
// scanner heard. No behaviour, no transmit-capable types.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace totem::armory {

using Mac = std::array<uint8_t, 6>;

// Also used as a bitmask: callers bitwise-or the underlying uint8_t values.
enum class Band : uint8_t { Ble = 1, Wifi24 = 2 };

struct BleAdv {
    Mac addr{};
    int8_t rssi{0};
    std::string name;                    // may be empty
    std::vector<uint16_t> serviceUuids;  // 16-bit SIG UUIDs
    std::optional<uint16_t> companyId;   // mfr-data company id, if present
    std::vector<uint8_t> mfrData;        // raw manufacturer-specific payload (ODID later)
};

enum class WifiType : uint8_t { Beacon, ProbeReq, ProbeResp, Data };

struct WifiFrame {
    Mac addr1{};  // receiver / dest
    Mac addr2{};  // transmitter / source
    int8_t rssi{0};
    uint8_t channel{0};
    WifiType type{WifiType::Beacon};
    std::vector<uint8_t> ssid;      // probe/beacon SSID bytes (may be empty = wildcard)
    std::vector<uint8_t> vendorIe;  // vendor-specific IE bytes (ODID later)
};

struct Observation {
    Band band;
    uint64_t t_ms;
    std::variant<BleAdv, WifiFrame> data;
};

}  // namespace totem::armory
