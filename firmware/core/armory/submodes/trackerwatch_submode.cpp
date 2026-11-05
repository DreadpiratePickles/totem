#include "core/armory/submodes/trackerwatch_submode.hpp"

#include <variant>

#include "core/armory/tracker.hpp"

namespace totem::armory {

void TrackerWatchSubmode::onObservation(const Observation& obs, DetectSink& sink) {
    if (obs.band != Band::Ble) return;
    const BleAdv* adv = std::get_if<BleAdv>(&obs.data);
    if (!adv) return;
    const auto m = matchTracker(*adv);
    if (!m || !m->separated) return;  // only a SEPARATED tracker is alert-worthy
    sink.onDetection(table_.upsert(Band::Ble, adv->addr, adv->rssi, obs.t_ms, trackerLabel(m->type),
                                   Category::Tracker));
}

}  // namespace totem::armory
