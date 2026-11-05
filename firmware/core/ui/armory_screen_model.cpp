#include "core/ui/armory_screen_model.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace totem::ui {

namespace {

using armory::Category;
using armory::Mac;
using armory::Submode;

std::optional<int64_t> getInt(const ferrum::Event& e, const char* key) {
    const ferrum::Value* v = e.data.get(key);
    if (!v || !v->is<int64_t>()) return std::nullopt;
    return v->as<int64_t>();
}

std::optional<Submode> getSubmode(const ferrum::Event& e) {
    auto n = getInt(e, "submode");
    if (!n || *n < 0 || *n > static_cast<int64_t>(Submode::TrackerWatch)) return std::nullopt;
    return static_cast<Submode>(*n);
}

std::optional<Mac> getAddr(const ferrum::Event& e) {
    const ferrum::Value* v = e.data.get("addr");
    if (!v || !v->is<ferrum::Value::Bytes>()) return std::nullopt;
    const auto& b = v->as<ferrum::Value::Bytes>();
    if (b.size() != 6) return std::nullopt;
    Mac m{};
    std::copy(b.begin(), b.end(), m.begin());
    return m;
}

int8_t clampRssi(int64_t n) { return static_cast<int8_t>(std::clamp<int64_t>(n, -128, 127)); }

}  // namespace

ArmoryScreenModel::ArmoryScreenModel()
    : tiles_{{{Submode::Watchlist, "Watchlist", false},
              {Submode::Foxhunter, "Foxhunter", false},
              {Submode::FlockWatch, "FlockWatch", false},
              {Submode::DroneWatch, "DroneWatch", false},
              {Submode::BleSurvey, "BleSurvey", false},
              {Submode::Sentinel, "Sentinel", false},
              {Submode::TrackerWatch, "TrackerWatch", false}}} {}

void ArmoryScreenModel::onEvent(const ferrum::Event& e) {
    if (!e.data.is<ferrum::Value::Map>()) return;

    if (e.topic == "armory.submode") {
        auto sm = getSubmode(e);
        const ferrum::Value* en = e.data.get("enabled");
        if (!sm || !en || !en->is<bool>()) return;
        tiles_[static_cast<size_t>(*sm)].enabled = en->as<bool>();
    } else if (e.topic == "armory.detection") {
        auto sm = getSubmode(e);
        auto addr = getAddr(e);
        auto rssi = getInt(e, "rssi");
        auto hits = getInt(e, "hits");
        auto cat = getInt(e, "category");
        const ferrum::Value* label = e.data.get("label");
        if (!sm || !addr || !rssi || !hits || !cat || !label || !label->is<std::string>()) return;
        if (*cat < 0 || *cat > static_cast<int64_t>(Category::Unknown) || *hits < 0) return;

        DetectRow row{label->as<std::string>(), *sm, clampRssi(*rssi), static_cast<uint32_t>(*hits),
                      static_cast<Category>(*cat)};
        const Key key{*sm, *addr};
        auto it = std::find(keys_.begin(), keys_.end(), key);
        if (it != keys_.end()) {  // upsert: drop the old position, re-insert at the front
            const auto idx = it - keys_.begin();
            keys_.erase(it);
            rows_.erase(rows_.begin() + idx);
        } else if (rows_.size() >= kMaxRows) {  // bounded: evict the oldest (back) row
            keys_.pop_back();
            rows_.pop_back();
        }
        keys_.insert(keys_.begin(), key);
        rows_.insert(rows_.begin(), std::move(row));
    } else if (e.topic == "armory.proximity") {
        auto sm = getSubmode(e);
        auto addr = getAddr(e);
        auto rssi = getInt(e, "rssi");
        if (!sm || !addr || !rssi) return;
        auto it = std::find(keys_.begin(), keys_.end(), Key{*sm, *addr});
        if (it != keys_.end()) rows_[static_cast<size_t>(it - keys_.begin())].rssi = clampRssi(*rssi);
    }
    // Any other topic leaves the model unchanged.
}

}  // namespace totem::ui
