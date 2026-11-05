#pragma once

// Tiered signature catalog for Flock Safety / ALPR surveillance cameras on 2.4 GHz.
//
// Two kinds of evidence point at a Flock camera:
//   - a Wi-Fi OUI whose vendor is Flock (owned by SignatureDb, keyed in FlockWatchSubmode), and
//   - an SSID / probe pattern this module catalogs.
// Each piece of evidence carries the Confidence it confers so the detector can report "possible"
// vs. "likely" instead of a flat yes/no, and the UI can glyph accordingly.
//
// HONESTY NOTE: the community tools (OUI-Spy "Flock-You", the DeFlock project) key on Wi-Fi OUIs
// and probe/SSID patterns, but the exact on-air bytes for a deployed Flock unit are not published
// and we have no device to capture them. Every entry below is marked `verified=false` and must be
// characterised against a real unit before hardware. A Possible/Likely hit is a LEAD, not a
// positive identification -- that is the whole point of the tier.

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/armory/detection.hpp"

namespace totem::armory {

// One SSID-substring rule. `needle` is matched case-insensitively as an ASCII substring of the
// SSID. `verified` records whether the bytes were confirmed against real hardware (all false today).
struct FlockSsidPattern {
    std::string_view needle;
    Confidence confidence;
    bool verified;
};

// The SSID-pattern tier. Today it holds only the documented simulator marker "deflock" (the
// DeFlock wildcard-probe stand-in) at Possible -- an unverified heuristic, deliberately the
// weakest tier. Add real, characterised patterns here (raising their tier and `verified`) as they
// are captured; the table is the single place to do so.
inline constexpr FlockSsidPattern kFlockSsidPatterns[] = {
    {"deflock", Confidence::Possible, /*verified=*/false},
};

// The confidence a Flock Wi-Fi OUI match confers. A hardware-vendor OUI is stronger evidence than
// a probe marker, but OUIs are shareable and spoofable and our vendor table is itself unverified,
// so an OUI hit is Likely, not Confirmed.
inline constexpr Confidence kFlockOuiConfidence = Confidence::Likely;

// Strongest SSID-pattern confidence matching `ssid`, or nullopt if none do. Bounds-checked: an
// SSID shorter than a needle (including empty) never matches and never reads out of range.
std::optional<Confidence> matchFlockSsid(const std::vector<uint8_t>& ssid);

}  // namespace totem::armory
