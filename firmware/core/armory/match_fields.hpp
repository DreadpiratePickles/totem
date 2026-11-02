#pragma once

// Armory per-field match predicates. Small, pure, header-only, reusable: SignatureDb
// (vendor signatures) and the Watchlist (user targets) both build on these so the
// matching semantics (case-insensitivity, empty-field safety) live in exactly one place.

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/armory/observation.hpp"

namespace totem::armory {

// True when the first 3 bytes of `mac` equal `oui`.
inline bool ouiHits(const Mac& mac, const std::array<uint8_t, 3>& oui) {
    return mac[0] == oui[0] && mac[1] == oui[1] && mac[2] == oui[2];
}

// True when the advertisement carries a manufacturer company id equal to `want`.
// An absent company id never hits.
inline bool companyHits(const std::optional<uint16_t>& have, uint16_t want) {
    return have.has_value() && *have == want;
}

// True when `want` is among the advertised 16-bit service UUIDs. Empty list never hits.
inline bool uuidHits(const std::vector<uint16_t>& have, uint16_t want) {
    return std::find(have.begin(), have.end(), want) != have.end();
}

// Case-insensitive (ASCII) substring test. An empty needle or empty name never hits
// (an empty needle must not match everything).
inline bool nameHits(const std::string& advName, const std::string& needle) {
    if (needle.empty() || advName.empty() || needle.size() > advName.size()) return false;
    const auto eq = [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) ==
               std::tolower(static_cast<unsigned char>(b));
    };
    return std::search(advName.begin(), advName.end(), needle.begin(), needle.end(), eq) !=
           advName.end();
}

}  // namespace totem::armory
