#pragma once

// Raw link-layer frame captured by the passive RF front end (Armory II / PCAP capture).
// Distinct from the Armory's parsed Observations: this carries the RAW bytes.

#include <cstdint>
#include <vector>

#include "core/armory/observation.hpp"

namespace totem::capture {

using totem::armory::Band;

struct CapturedFrame {
    Band band;
    uint8_t channel;             // Wi-Fi 1..14 or BLE adv 37/38/39
    int8_t rssi;                 // dBm
    uint64_t t_us;               // capture timestamp, microseconds
    std::vector<uint8_t> bytes;  // raw link-layer frame (802.11 MPDU or BLE LL PDU)
};

}  // namespace totem::capture
