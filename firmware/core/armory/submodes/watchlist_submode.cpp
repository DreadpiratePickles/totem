#include "core/armory/submodes/watchlist_submode.hpp"

#include <variant>

namespace totem::armory {

void WatchlistSubmode::onObservation(const Observation& obs, DetectSink& sink) {
    if (obs.band != Band::Ble) return;
    const BleAdv* adv = std::get_if<BleAdv>(&obs.data);
    if (!adv) return;

    std::string label;
    Category cat = Category::Unknown;
    if (auto m = db_.match(*adv)) {
        label = m->vendor;
        cat = m->category;
    } else if (auto tag = wl_.matches(*adv)) {
        label = *tag;
    } else {
        return;
    }
    sink.onDetection(table_.upsert(Band::Ble, adv->addr, adv->rssi, obs.t_ms, std::move(label), cat));
}

}  // namespace totem::armory
