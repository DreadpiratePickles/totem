#pragma once

#include <cstdint>

#include "core/armory/detection_table.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/submode.hpp"

namespace totem::armory {

// Passive 2.4 GHz detector for Flock Safety surveillance cameras (OUI-Spy "Flock-You").
// Two independent paths, both reporting Category::Camera with label "Flock Safety":
//   1. OUI: SignatureDb::match(WifiFrame) (addr2 then addr1) hits a signature whose vendor
//      starts with "Flock". NOTE: the seeded DB's Flock entry is name-only (no OUI), so this
//      path only fires once a Flock OUI is added to the DB.
//   2. Probe marker: a ProbeReq whose SSID contains kProbeMarker as a case-insensitive ASCII
//      substring. SIM MARKER: the bytes 64 65 66 6C 6F 63 6B ("deflock"), standing in for the
//      DeFlock wildcard-probe signature until the real on-air bytes are characterised.
// All SSID access is bounds-checked (empty / shorter-than-marker SSIDs never match).
// Holds a reference: the db must outlive the submode.
class FlockWatchSubmode : public IDetectorSubmode {
public:
    static constexpr const char* kProbeMarker = "deflock";
    static constexpr const char* kLabel = "Flock Safety";
    // Rows not seen for kTtlMs are dropped from the table on tick() (5 minutes).
    static constexpr uint64_t kTtlMs = 300000;

    explicit FlockWatchSubmode(const SignatureDb& db) : db_(db), table_(Submode::FlockWatch) {}

    Submode id() const override { return Submode::FlockWatch; }
    uint8_t bands() const override { return static_cast<uint8_t>(Band::Wifi24); }
    void onObservation(const Observation& obs, DetectSink& sink) override;
    void tick(uint64_t now_ms, DetectSink&) override { table_.expire(now_ms, kTtlMs); }

private:
    const SignatureDb& db_;
    DetectionTable table_;
};

}  // namespace totem::armory
