#include "core/armory/submodes/flockwatch_submode.hpp"

#include <algorithm>
#include <optional>
#include <variant>

#include "core/armory/flock_signatures.hpp"

namespace totem::armory {

namespace {

bool isFlockVendor(const std::string& vendor) { return vendor.rfind("Flock", 0) == 0; }

}  // namespace

void FlockWatchSubmode::onObservation(const Observation& obs, DetectSink& sink) {
    if (obs.band != Band::Wifi24) return;
    const WifiFrame* f = std::get_if<WifiFrame>(&obs.data);
    if (!f) return;

    // Combine the two kinds of evidence into the strongest confidence seen. An OUI vendor match is
    // Likely; the SSID-pattern tier (ProbeReq only) contributes its own, usually weaker, level.
    std::optional<Confidence> conf;
    if (auto m = db_.match(*f); m && isFlockVendor(m->vendor)) conf = kFlockOuiConfidence;
    if (f->type == WifiType::ProbeReq) {
        if (auto s = matchFlockSsid(f->ssid)) conf = conf ? std::max(*conf, *s) : *s;
    }
    if (!conf) return;

    // A Possible hit is an unconfirmed lead: say so in the label ("Flock Safety?") rather than
    // assert. Likely/Confirmed keep the plain label.
    const char* label = *conf == Confidence::Possible ? kLabelPossible : kLabel;
    sink.onDetection(
        table_.upsert(Band::Wifi24, f->addr2, f->rssi, obs.t_ms, label, Category::Camera, *conf));
}

}  // namespace totem::armory
