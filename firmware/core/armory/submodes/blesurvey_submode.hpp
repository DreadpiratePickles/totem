#pragma once

#include "core/armory/detection_table.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/submode.hpp"

namespace totem::armory {

// Logs every BLE adv: vendor label when the signature DB knows it, else "unknown".
// Holds a reference: the db must outlive the submode.
class BleSurveySubmode : public IDetectorSubmode {
public:
    explicit BleSurveySubmode(const SignatureDb& db) : db_(db), table_(Submode::BleSurvey) {}

    Submode id() const override { return Submode::BleSurvey; }
    uint8_t bands() const override { return static_cast<uint8_t>(Band::Ble); }
    void onObservation(const Observation& obs, DetectSink& sink) override;
    // Rows not seen for kTtlMs are dropped from the table on tick() (5 minutes).
    static constexpr uint64_t kTtlMs = 300000;
    void tick(uint64_t now_ms, DetectSink&) override { table_.expire(now_ms, kTtlMs); }

private:
    const SignatureDb& db_;
    DetectionTable table_;
};

}  // namespace totem::armory
