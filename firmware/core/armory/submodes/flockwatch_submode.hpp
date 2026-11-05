#pragma once

#include <cstdint>

#include "core/armory/detection_table.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/submode.hpp"

namespace totem::armory {

// Passive 2.4 GHz detector for Flock Safety surveillance cameras (OUI-Spy "Flock-You").
// Two independent kinds of evidence, both reporting Category::Camera, combined into the strongest
// confidence seen (see core/armory/flock_signatures.hpp for the tiers and the honesty note):
//   1. OUI: SignatureDb::match(WifiFrame) (addr2 then addr1) hits a signature whose vendor
//      starts with "Flock" -> Likely. NOTE: the seeded DB's Flock entry is name-only (no OUI),
//      so this path only fires once a Flock OUI is added to the DB.
//   2. SSID pattern: a ProbeReq whose SSID matches kFlockSsidPatterns -> that pattern's tier
//      (today only the unverified "deflock" marker at Possible).
// A Possible-only hit is labelled "Flock Safety?" to flag that it is an unconfirmed lead; a
// Likely/Confirmed hit is labelled "Flock Safety". All SSID access is bounds-checked.
// Holds a reference: the db must outlive the submode.
class FlockWatchSubmode : public IDetectorSubmode {
public:
    static constexpr const char* kLabel = "Flock Safety";
    static constexpr const char* kLabelPossible = "Flock Safety?";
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
