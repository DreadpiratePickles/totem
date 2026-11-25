#pragma once

// Armory user watchlist: the user's own watch targets (OUI-Spy "Detector" watchlist).
// Matches via the same per-field predicates SignatureDb uses (match_fields.hpp), so a
// user-added OUI / name / UUID / company id behaves identically to a signature match.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/armory/observation.hpp"

namespace totem::armory {

// One watch target. Any populated field that hits matches the entry; empty fields are
// skipped. An entry with no populated field never matches.
struct WatchEntry {
    std::optional<std::array<uint8_t, 3>> oui;
    std::optional<Mac> mac;                 // full-MAC exact match
    std::optional<std::string> name;        // case-insensitive substring
    std::optional<uint16_t> uuid;
    std::optional<uint16_t> companyId;
    std::string tag;                        // label returned on a match
};

class Watchlist {
public:
    static constexpr size_t kMaxEntries = 256;
    static constexpr size_t kMaxText = 64;  // name and tag

    // False, with nothing added, when the list is full or a text field is too long.
    bool add(WatchEntry e);
    // Tag of the first entry (in insertion order) that matches, or nullopt.
    std::optional<std::string> matches(const BleAdv& adv) const;

    size_t size() const { return entries_.size(); }

private:
    std::vector<WatchEntry> entries_;
};

}  // namespace totem::armory
