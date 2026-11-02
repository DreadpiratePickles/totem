#include "core/armory/submodes/foxhunter_submode.hpp"

#include <variant>

namespace totem::armory {

void FoxhunterSubmode::onObservation(const Observation& obs, DetectSink& sink) {
    if (!target_ || obs.band != Band::Ble) return;
    const BleAdv* adv = std::get_if<BleAdv>(&obs.data);
    if (!adv || adv->addr != *target_) return;
    sink.onProximity(Proximity{adv->addr, adv->rssi, rssiToCloseness(adv->rssi), Submode::Foxhunter});
}

}  // namespace totem::armory
