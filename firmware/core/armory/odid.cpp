#include "core/armory/odid.hpp"

#include <cstddef>
#include <utility>

namespace totem::armory {

namespace {

constexpr size_t kMsgLen = 25;
constexpr size_t kSerialOff = 2;  // UAS-ID starts at byte 2 (byte 1 is the ID/UA type)
constexpr size_t kSerialLen = 20;
constexpr size_t kLatOff = 5;  // Location lat_e7 at bytes [5,9), lon_e7 at [9,13)
constexpr size_t kLonOff = 9;
constexpr uint8_t kTypeBasicId = 0x0;
constexpr uint8_t kTypeLocation = 0x1;
constexpr uint8_t kTypeLastSingle = 0x5;  // Operator ID, the last type allowed inside a pack
constexpr uint8_t kTypePack = 0xF;
constexpr size_t kPackHeaderLen = 3;    // type/version, single message size, message count
constexpr size_t kPackMaxMessages = 9;  // ODID_PACK_MAX_MESSAGES
constexpr size_t kWifiIeHeaderLen = 5;  // OUI, OUI type, message counter

// Little-endian int32 assembled byte-by-byte (endianness/alignment independent). The caller
// guarantees p[0..3] are in range (they lie inside a message that passed the 25-byte guard).
int32_t readLe32(const uint8_t* p) {
    const uint32_t v = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                       (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    return static_cast<int32_t>(v);
}

// Fold one whole 25-byte message (m[0 .. kMsgLen) in range) into out. First of each type wins;
// types this subset does not use are ignored.
void addMessage(const uint8_t* m, OdidMessage& out) {
    const uint8_t type = static_cast<uint8_t>(m[0] >> 4);
    if (type == kTypeBasicId) {
        if (out.basic) return;
        size_t n = 0;
        while (n < kSerialLen && m[kSerialOff + n] != 0) ++n;
        if (n == 0) return;  // empty serial is not a valid Basic ID
        OdidBasicId id;
        id.serial.assign(reinterpret_cast<const char*>(m + kSerialOff), n);
        out.basic = std::move(id);
    } else if (type == kTypeLocation) {
        if (out.loc) return;
        out.loc = OdidLocation{readLe32(m + kLatOff), readLe32(m + kLonOff)};
    }
}

// True when the payload is a well-formed pack; only then is out touched. Nothing in the pack is used
// unless all of it is valid.
bool addPack(const uint8_t* data, size_t size, OdidMessage& out) {
    if (size < kPackHeaderLen || data[1] != kMsgLen) return false;
    const size_t count = data[2];
    if (count == 0 || count > kPackMaxMessages) return false;
    if ((size - kPackHeaderLen) / kMsgLen < count) return false;  // truncated
    const uint8_t* msgs = data + kPackHeaderLen;
    for (size_t i = 0; i < count; ++i)
        if ((msgs[i * kMsgLen] >> 4) > kTypeLastSingle) return false;  // nested pack or reserved type
    for (size_t i = 0; i < count; ++i) addMessage(msgs + i * kMsgLen, out);
    return true;
}

}  // namespace

std::optional<OdidMessage> parseOdid(const std::vector<uint8_t>& payload) {
    OdidMessage out;
    const size_t size = payload.size();
    const uint8_t* data = payload.data();

    if (size > 0 && (data[0] >> 4) == kTypePack) {
        if (!addPack(data, size, out)) return std::nullopt;
    } else {
        // BOUNDS: only ever read a whole message that lies entirely inside the payload. Written
        // as `size - offset >= kMsgLen` (offset <= size always holds) so it cannot overflow.
        for (size_t offset = 0; size - offset >= kMsgLen; offset += kMsgLen) {
            const uint8_t* m = data + offset;
            if ((m[0] >> 4) == kTypePack) break;  // a pack must be the whole payload
            addMessage(m, out);
        }
    }

    if (!out.basic && !out.loc) return std::nullopt;
    return out;
}

std::optional<OdidMessage> parseOdidServiceData(const std::vector<uint8_t>& serviceData) {
    // BLE carrier: [app code 0x0D][message counter][message(s)...]. Need at least the 2-byte header.
    if (serviceData.size() < 2 || serviceData[0] != kOdidAppCode) return std::nullopt;
    return parseOdid(std::vector<uint8_t>(serviceData.begin() + 2, serviceData.end()));
}

std::optional<OdidMessage> parseOdidWifiVendorIe(const std::vector<uint8_t>& ie) {
    if (ie.size() < kWifiIeHeaderLen) return std::nullopt;
    if (ie[0] != 0xFA || ie[1] != 0x0B || ie[2] != 0xBC || ie[3] != kOdidAppCode) return std::nullopt;
    return parseOdid(std::vector<uint8_t>(ie.begin() + kWifiIeHeaderLen, ie.end()));
}

}  // namespace totem::armory
