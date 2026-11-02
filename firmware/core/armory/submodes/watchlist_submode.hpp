#pragma once

#include "core/armory/detection_table.hpp"
#include "core/armory/signature_db.hpp"
#include "core/armory/submode.hpp"
#include "core/armory/watchlist.hpp"

namespace totem::armory {

// Flags BLE advs that hit the signature DB or the user watchlist. Holds references: the
// db and watchlist must outlive the submode.
class WatchlistSubmode : public IDetectorSubmode {
public:
    WatchlistSubmode(const SignatureDb& db, const Watchlist& wl) : db_(db), wl_(wl), table_(Submode::Watchlist) {}

    Submode id() const override { return Submode::Watchlist; }
    uint8_t bands() const override { return static_cast<uint8_t>(Band::Ble); }
    void onObservation(const Observation& obs, DetectSink& sink) override;
    void tick(uint64_t, DetectSink&) override {}

private:
    const SignatureDb& db_;
    const Watchlist& wl_;
    DetectionTable table_;
};

}  // namespace totem::armory
