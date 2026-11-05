#pragma once

// Shared per-addr de-dupe helper for detector submodes (Tasks 4-8). One Detection row per
// addr: the first sighting creates it (hits=1, firstSeen=lastSeen=t); a repeat bumps hits,
// advances lastSeen and refreshes rssi/label/category. Submodes call upsert() then emit the
// returned row to DetectSink::onDetection (an upsert on the sink side too).

#include <cstdint>
#include <map>
#include <string>
#include <utility>

#include "core/armory/detection.hpp"

namespace totem::armory {

class DetectionTable {
public:
    // Hard row cap so memory is bounded even if nobody calls expire() (BLE random private
    // addresses rotate, so a survey would otherwise grow without limit on the ESP32 heap).
    static constexpr size_t kMaxRows = 256;

    explicit DetectionTable(Submode source) : source_(source) {}

    // Returns the (new or updated) row. The reference is valid until the next erase/clear.
    // Inserting a NEW addr into a full table first evicts the row with the oldest lastSeen;
    // updating an existing addr never evicts.
    const Detection& upsert(Band band, const Mac& addr, int8_t rssi, uint64_t t_ms,
                            std::string label, Category category = Category::Unknown,
                            Confidence confidence = Confidence::Confirmed) {
        auto it = rows_.find(addr);
        if (it == rows_.end()) {
            if (rows_.size() >= kMaxRows) evictOldest();
            Detection d{band, addr, rssi, std::move(label), source_, t_ms, t_ms, 1, category, confidence};
            return rows_.emplace(addr, std::move(d)).first->second;
        }
        Detection& d = it->second;
        ++d.hits;
        if (t_ms > d.lastSeen) d.lastSeen = t_ms;
        d.rssi = rssi;
        d.label = std::move(label);
        d.category = category;
        d.confidence = confidence;
        return d;
    }

    const Detection* find(const Mac& addr) const {
        auto it = rows_.find(addr);
        return it == rows_.end() ? nullptr : &it->second;
    }

    // Drop rows not seen for more than ttl_ms (for tick()-driven expiry in later submodes).
    size_t expire(uint64_t now_ms, uint64_t ttl_ms) {
        size_t n = 0;
        for (auto it = rows_.begin(); it != rows_.end();) {
            if (now_ms > it->second.lastSeen && now_ms - it->second.lastSeen > ttl_ms) {
                it = rows_.erase(it);
                ++n;
            } else {
                ++it;
            }
        }
        return n;
    }

    size_t size() const { return rows_.size(); }
    void clear() { rows_.clear(); }

private:
    void evictOldest() {
        auto oldest = rows_.begin();
        for (auto it = rows_.begin(); it != rows_.end(); ++it)
            if (it->second.lastSeen < oldest->second.lastSeen) oldest = it;
        if (oldest != rows_.end()) rows_.erase(oldest);
    }

    Submode source_;
    std::map<Mac, Detection> rows_;
};

}  // namespace totem::armory
