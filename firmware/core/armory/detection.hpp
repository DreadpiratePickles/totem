#pragma once

// Armory detection vocabulary: what a detector submode reports to its sink.
// Pure value types; no behaviour, nothing transmit-capable.

#include <cstdint>
#include <string>

#include "core/armory/observation.hpp"
#include "core/armory/signature.hpp"

namespace totem::armory {

enum class Submode : uint8_t {
    Watchlist,
    Foxhunter,
    FlockWatch,
    DroneWatch,
    BleSurvey,
    Sentinel,
    TrackerWatch
};

// How sure the submode is that this row is what its label says. Deterministic detectors
// (watchlist OUI, drone serial, a tracker's standard service UUID) are Confirmed; heuristic
// matches (a Flock SSID marker, a shared/spoofable vendor OUI) surface a weaker tier so the UI
// can say "possible" rather than assert. Ordered weakest..strongest, so std::max combines two
// pieces of evidence into the stronger one.
enum class Confidence : uint8_t { Possible, Likely, Confirmed };

struct Detection {
    Band band;
    Mac addr;
    int8_t rssi;
    std::string label;  // vendor/category, watchlist tag, or drone serial
    Submode source;
    uint64_t firstSeen, lastSeen;
    uint32_t hits;
    Category category{Category::Unknown};       // for UI glyphing (surveillance categories)
    Confidence confidence{Confidence::Confirmed};  // deterministic detectors are Confirmed
    bool coTravel{false};  // TrackerWatch: heard over time and across wearer movement (co_travel.hpp)
};

struct Proximity {
    Mac addr;
    int8_t rssi;
    uint8_t closeness;  // 0..255, higher = nearer
    Submode source;
};

// Receiver of submode output. onDetection is an UPSERT keyed by addr within one submode
// (Detection::source says which; a sink fed by several submodes should key by
// (source, addr)). A submode re-emits the updated row (hits/lastSeen/rssi bumped) on every
// repeat from the same addr, so a sink keeps one logical row per addr rather than appending.
struct DetectSink {
    virtual void onDetection(const Detection&) = 0;
    virtual void onProximity(const Proximity&) = 0;
    virtual ~DetectSink() = default;
};

}  // namespace totem::armory
