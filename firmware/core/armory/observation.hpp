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

enum class BleAddrType : uint8_t { Public = 0, RandomStatic, RandomResolvable, RandomNonResolvable };
enum class BlePhy : uint8_t { Le1M = 0, Le2M, LeCoded };

struct ServiceData {               // AD type 0x16 (service data)
    uint16_t uuid{0};
    std::vector<uint8_t> bytes;
};

struct BleAdv {
    Mac addr{};
    int8_t rssi{0};
    std::string name;                    // may be empty
    std::vector<uint16_t> serviceUuids;  // 16-bit SIG UUIDs
    std::optional<uint16_t> companyId;   // mfr-data company id, if present
    std::vector<uint8_t> mfrData;        // raw manufacturer-specific payload
    // --- R2 additions (defaulted; unblock correct ODID/tracker/MAC-rand matching in R5) ---
    BleAddrType addrType{BleAddrType::Public};  // gate OUI matching on this
    std::vector<ServiceData> serviceData;       // ODID 0xFFFA, trackers 0xFCB2/0xFEAA
    BlePhy phy{BlePhy::Le1M};
    std::optional<int8_t> txPower;              // AD 0x0A, if present
};

enum class WifiType : uint8_t { Beacon, ProbeReq, ProbeResp, Data, Action };

struct InfoElement {  // 802.11 information element, ordered as received
    uint8_t tagId{0};
    std::vector<uint8_t> bytes;
};

struct WifiFrame {
    Mac addr1{};  // receiver / dest
    Mac addr2{};  // transmitter / source
    int8_t rssi{0};
    uint8_t channel{0};
    WifiType type{WifiType::Beacon};
    std::vector<uint8_t> ssid;      // probe/beacon SSID bytes (may be empty = wildcard)
    std::vector<uint8_t> vendorIe;  // first vendor-specific IE bytes (kept for back-compat)
    // --- R2 additions (defaulted; unblock probe fingerprinting / NAN Action in R5) ---
    Mac addr3{};                    // BSSID
    std::vector<InfoElement> ies;   // ordered IE list
    uint16_t seq{0};                // sequence number
};

struct Observation {
    Band band;
    uint64_t t_ms;
    std::variant<BleAdv, WifiFrame> data;
};

}  // namespace totem::armory
