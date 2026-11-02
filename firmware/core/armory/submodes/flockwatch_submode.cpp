#include "core/armory/submodes/flockwatch_submode.hpp"

#include <cstddef>
#include <string_view>
#include <variant>

namespace totem::armory {

namespace {

constexpr uint8_t lower(uint8_t c) { return (c >= 'A' && c <= 'Z') ? static_cast<uint8_t>(c + 32) : c; }

// Case-insensitive ASCII substring search over raw bytes. Every index is bounded by
// ssid.size(): an SSID shorter than the needle (including empty) returns false without
// reading any byte.
bool ssidContains(const std::vector<uint8_t>& ssid, std::string_view needle) {
    if (needle.empty() || ssid.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= ssid.size(); ++i) {
        size_t j = 0;
        while (j < needle.size() && lower(ssid[i + j]) == lower(static_cast<uint8_t>(needle[j]))) ++j;
        if (j == needle.size()) return true;
    }
    return false;
}

bool isFlockVendor(const std::string& vendor) { return vendor.rfind("Flock", 0) == 0; }

}  // namespace

void FlockWatchSubmode::onObservation(const Observation& obs, DetectSink& sink) {
    if (obs.band != Band::Wifi24) return;
    const WifiFrame* f = std::get_if<WifiFrame>(&obs.data);
    if (!f) return;

    bool hit = false;
    if (auto m = db_.match(*f); m && isFlockVendor(m->vendor)) {
        hit = true;
    } else if (f->type == WifiType::ProbeReq && ssidContains(f->ssid, kProbeMarker)) {
        hit = true;
    }
    if (!hit) return;

    sink.onDetection(table_.upsert(Band::Wifi24, f->addr2, f->rssi, obs.t_ms, kLabel, Category::Camera));
}

}  // namespace totem::armory
