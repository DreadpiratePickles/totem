#include "core/armory/submodes/blesurvey_submode.hpp"

#include <variant>

#include "core/armory/ble_fingerprint.hpp"

namespace totem::armory {

void BleSurveySubmode::onObservation(const Observation& obs, DetectSink& sink) {
    if (obs.band != Band::Ble) return;
    const BleAdv* adv = std::get_if<BleAdv>(&obs.data);
    if (!adv) return;

    std::string label = "unknown";
    Category cat = Category::Unknown;
    if (auto m = db_.match(*adv)) {
        label = m->vendor;
        cat = m->category;
    } else if (adv->addrType != BleAddrType::Public) {
        // No vendor match and a rotating random address -- the address is a dead end, so tag the row
        // with the AD-structure fingerprint. Rotations of one device share the tag, making them
        // correlatable even though every rotation has a fresh MAC.
        label = "unknown " + fingerprintTag(adStructureFingerprint(*adv));
    }
    sink.onDetection(table_.upsert(Band::Ble, adv->addr, adv->rssi, obs.t_ms, std::move(label), cat));
}

}  // namespace totem::armory
