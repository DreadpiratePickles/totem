#include "core/armory/submodes/dronewatch_submode.hpp"

#include <optional>
#include <string>
#include <variant>

#include "core/armory/odid.hpp"

namespace totem::armory {

namespace {
constexpr uint8_t kVendorSpecificIe = 221;
}

void DroneWatchSubmode::onObservation(const Observation& obs, DetectSink& sink) {
    const Mac* addr = nullptr;
    int8_t rssi = 0;
    Band band = obs.band;
    std::optional<OdidMessage> msg;

    if (const auto* adv = std::get_if<BleAdv>(&obs.data)) {
        addr = &adv->addr;
        rssi = adv->rssi;
        band = Band::Ble;
        // BLE Remote ID rides in the Service-Data AD, UUID 0xFFFA (not manufacturer data).
        for (const auto& sd : adv->serviceData) {
            if (sd.uuid == kOdidBleServiceUuid) {
                msg = parseOdidServiceData(sd.bytes);
                break;
            }
        }
    } else if (const auto* f = std::get_if<WifiFrame>(&obs.data)) {
        addr = &f->addr2;
        rssi = f->rssi;
        band = Band::Wifi24;
        msg = parseOdidWifiVendorIe(f->vendorIe);
        // vendorIe is only the first vendor element; Remote ID may be a later one.
        for (const auto& e : f->ies) {
            if (msg) break;
            if (e.tagId == kVendorSpecificIe) msg = parseOdidWifiVendorIe(e.bytes);
        }
    } else {
        return;
    }

    if (!msg || !msg->basic) return;

    std::string label = msg->basic->serial;
    if (msg->loc) {
        label += " @" + std::to_string(msg->loc->lat_e7) + "," + std::to_string(msg->loc->lon_e7);
    }
    sink.onDetection(table_.upsert(band, *addr, rssi, obs.t_ms, std::move(label), Category::Drone));
}

}  // namespace totem::armory
