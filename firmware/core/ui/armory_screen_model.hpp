#pragma once
// Armory screen presentation model: a six-tile submode toggle strip + a live detection feed.
// Pure data + bus binding -- NO LVGL here (so the unit test links without a display,
// preserving the Phase-0 boundary). ArmoryScreenLvgl renders; this type only decides WHAT to
// show, never how to draw it.
//
// Binding (ArmoryScreenModel::onEvent) -- it consumes the EXACT ferrum::Value::Map payloads
// ArmoryService publishes (see core/services/armory_service.hpp; ints are int64, a Mac is a
// 6-byte Value::Bytes):
//
//   topic "armory.submode"    { "submode": int (armory::Submode), "enabled": bool }
//       -> sets tiles()[submode].enabled.
//
//   topic "armory.detection"  { "band": int, "addr": Bytes[6], "rssi": int, "label": str,
//                               "submode": int, "hits": int, "category": int }
//       -> UPSERTS one row keyed by (submode, addr) -- the sink-side key armory/detection.hpp
//          prescribes for a sink fed by several submodes. The row carries label / source
//          submode / rssi / hits / category and is moved to the FRONT (most recent first).
//          A new row beyond kMaxRows evicts the oldest (back) row, so memory stays bounded.
//
//   topic "armory.proximity"  { "addr": Bytes[6], "rssi": int, "closeness": int, "submode": int }
//       -> OPTIONAL refinement: if a row for (submode, addr) already exists, refresh its rssi
//          (the Foxhunter/Sentinel Geiger readout). It never creates a row and never reorders.
//
// Unknown topics, non-map payloads, a wrong-size addr, out-of-range submode/category and type
// mismatches are ignored, leaving the model unchanged.
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/armory/detection.hpp"
#include "core/armory/signature.hpp"
#include "core/bus/event.hpp"

namespace totem::ui {

// One toggle-strip tile. `label` points at static storage.
struct SubmodeTile {
    armory::Submode id;
    const char* label;
    bool enabled;
};

// One feed row, as plain values. The 6-byte addr key is held internally by the model.
struct DetectRow {
    std::string label;
    armory::Submode source;
    int8_t rssi;
    uint32_t hits;
    armory::Category cat;
};

// Subscribe onEvent to "armory.submode" + "armory.detection" (+ "armory.proximity");
// read tiles()/rows() each frame.
class ArmoryScreenModel {
public:
    static constexpr size_t kMaxRows = 64;

    ArmoryScreenModel();

    void onEvent(const ferrum::Event& e);
    // Indexed by static_cast<size_t>(armory::Submode): Watchlist .. TrackerWatch.
    const std::array<SubmodeTile, 7>& tiles() const { return tiles_; }
    // Most-recent-first.
    const std::vector<DetectRow>& rows() const { return rows_; }

private:
    using Key = std::pair<armory::Submode, armory::Mac>;

    std::array<SubmodeTile, 7> tiles_;
    std::vector<Key> keys_;  // parallel to rows_
    std::vector<DetectRow> rows_;
};

}  // namespace totem::ui
