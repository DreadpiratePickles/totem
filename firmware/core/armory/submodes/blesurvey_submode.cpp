#include "core/armory/submodes/blesurvey_submode.hpp"

#include <variant>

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
    }
    sink.onDetection(table_.upsert(Band::Ble, adv->addr, adv->rssi, obs.t_ms, std::move(label), cat));
}

}  // namespace totem::armory
