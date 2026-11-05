#include "core/armory/flock_signatures.hpp"

#include <algorithm>
#include <cstddef>

namespace totem::armory {

namespace {

constexpr uint8_t lower(uint8_t c) { return (c >= 'A' && c <= 'Z') ? static_cast<uint8_t>(c + 32) : c; }

// Case-insensitive ASCII substring search over raw bytes. Every index is bounded by ssid.size():
// an SSID shorter than the needle (including empty) returns false without reading any byte.
bool ssidContains(const std::vector<uint8_t>& ssid, std::string_view needle) {
    if (needle.empty() || ssid.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= ssid.size(); ++i) {
        size_t j = 0;
        while (j < needle.size() && lower(ssid[i + j]) == lower(static_cast<uint8_t>(needle[j]))) ++j;
        if (j == needle.size()) return true;
    }
    return false;
}

}  // namespace

std::optional<Confidence> matchFlockSsid(const std::vector<uint8_t>& ssid) {
    std::optional<Confidence> best;
    for (const auto& p : kFlockSsidPatterns) {
        if (!ssidContains(ssid, p.needle)) continue;
        best = best ? std::max(*best, p.confidence) : p.confidence;
    }
    return best;
}

}  // namespace totem::armory
