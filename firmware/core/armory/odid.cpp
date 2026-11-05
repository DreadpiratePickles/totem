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

// Little-endian int32 assembled byte-by-byte (endianness/alignment independent). The caller
// guarantees p[0..3] are in range (they lie inside a message that passed the 25-byte guard).
int32_t readLe32(const uint8_t* p) {
    const uint32_t v = static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
                       (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    return static_cast<int32_t>(v);
}

}  // namespace

std::optional<OdidMessage> parseOdid(const std::vector<uint8_t>& payload) {
    OdidMessage out;
    const size_t size = payload.size();
    const uint8_t* data = payload.data();

    // BOUNDS: only ever read a whole message that lies entirely inside the payload. Written
    // as `size - offset >= kMsgLen` (offset <= size always holds) so it cannot overflow.
    for (size_t offset = 0; size - offset >= kMsgLen; offset += kMsgLen) {
        const uint8_t* m = data + offset;  // m[0 .. kMsgLen) is in range
        const uint8_t type = static_cast<uint8_t>(m[0] >> 4);

        if (type == kTypeBasicId) {
            if (out.basic) continue;  // first wins
            size_t n = 0;
            while (n < kSerialLen && m[kSerialOff + n] != 0) ++n;
            if (n == 0) continue;  // empty serial is not a valid Basic ID
            OdidBasicId id;
            id.serial.assign(reinterpret_cast<const char*>(m + kSerialOff), n);
            out.basic = std::move(id);
        } else if (type == kTypeLocation) {
            if (out.loc) continue;  // first wins
            out.loc = OdidLocation{readLe32(m + kLatOff), readLe32(m + kLonOff)};
        }
        // any other type: skipped
    }

    if (!out.basic && !out.loc) return std::nullopt;
    return out;
}

std::optional<OdidMessage> parseOdidServiceData(const std::vector<uint8_t>& serviceData) {
    // BLE carrier: [app code 0x0D][message counter][message(s)...]. Need at least the 2-byte header.
    if (serviceData.size() < 2 || serviceData[0] != kOdidAppCode) return std::nullopt;
    return parseOdid(std::vector<uint8_t>(serviceData.begin() + 2, serviceData.end()));
}

}  // namespace totem::armory
