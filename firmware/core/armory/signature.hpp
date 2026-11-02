#pragma once

// Armory vendor-signature vocabulary: what a known surveillance / tracking / drone
// product looks like on the air, and what a successful identification reports.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace totem::armory {

enum class Category : uint8_t { Tracker, Camera, Bodycam, Drone, Glasses, Unknown };

struct Signature {
    std::string vendor;  // "DJI", "Axon", "Flock Safety", "Ring", ...
    Category category{Category::Unknown};
    std::vector<std::array<uint8_t, 3>> ouiPrefixes;  // match first 3 MAC bytes
    std::vector<uint16_t> companyIds;
    std::vector<uint16_t> serviceUuids;
    std::vector<std::string> nameSubstrings;  // case-insensitive substring
};

struct Match {
    std::string vendor;
    Category category{Category::Unknown};
};

}  // namespace totem::armory
