#pragma once

#include <cstdint>

#include "core/armory/detection_table.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/submode.hpp"

namespace totem::armory {

// OUI-Spy "AXEOFF": fully passive, headless detector for Axon equipment (body cams, Taser,
// Fleet). Needs no UI and no watchlist; purely signature-driven. Only a BLE adv whose
// SignatureDb match has vendor == kAxonVendor produces output (every other signature is
// ignored). On a hit it emits BOTH a Detection (Category::Bodycam, label = vendor, source
// Sentinel, de-duped per addr) AND a Proximity (source Sentinel) so the service can sound
// the AXEOFF cadence, distinct from Foxhunter. RSSI -> closeness uses the shared
// rssiToCloseness() (closeness.hpp). Holds a reference: the db must outlive the submode.
class SentinelSubmode : public IDetectorSubmode {
public:
    static constexpr const char* kAxonVendor = "Axon";  // must equal the seed's Axon vendor string
    // Rows not seen for kTtlMs are dropped from the table on tick() (5 minutes).
    static constexpr uint64_t kTtlMs = 300000;

    explicit SentinelSubmode(const SignatureDb& db) : db_(db), table_(Submode::Sentinel) {}

    Submode id() const override { return Submode::Sentinel; }
    uint8_t bands() const override { return static_cast<uint8_t>(Band::Ble); }
    void onObservation(const Observation& obs, DetectSink& sink) override;
    void tick(uint64_t now_ms, DetectSink&) override { table_.expire(now_ms, kTtlMs); }

private:
    const SignatureDb& db_;
    DetectionTable table_;
};

}  // namespace totem::armory
