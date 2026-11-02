#include "core/armory/submodes/sentinel_submode.hpp"

#include <variant>

#include "core/armory/closeness.hpp"

namespace totem::armory {

void SentinelSubmode::onObservation(const Observation& obs, DetectSink& sink) {
    if (obs.band != Band::Ble) return;
    const BleAdv* adv = std::get_if<BleAdv>(&obs.data);
    if (!adv) return;

    // Axon-specific: any other vendor (even a matching Camera/Drone) is ignored.
    auto m = db_.match(*adv);
    if (!m || m->vendor != kAxonVendor) return;

    sink.onDetection(table_.upsert(Band::Ble, adv->addr, adv->rssi, obs.t_ms, m->vendor, Category::Bodycam));
    sink.onProximity(Proximity{adv->addr, adv->rssi, rssiToCloseness(adv->rssi), Submode::Sentinel});
}

}  // namespace totem::armory
