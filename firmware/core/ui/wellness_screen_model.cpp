#include "core/ui/wellness_screen_model.hpp"

#include <cstdint>
#include <limits>
#include <optional>

namespace totem::ui {

namespace {

std::optional<int> getInt(const ferrum::Event& e, const char* key) {
    const ferrum::Value* v = e.data.get(key);
    if (!v || !v->is<int64_t>()) return std::nullopt;
    const int64_t n = v->as<int64_t>();
    // Reject values that don't fit int rather than truncating (consistency with the other models).
    if (n < std::numeric_limits<int>::min() || n > std::numeric_limits<int>::max()) return std::nullopt;
    return static_cast<int>(n);
}

}  // namespace

void WellnessScreenModel::onEvent(const ferrum::Event& e) {
    if (!e.data.is<ferrum::Value::Map>()) return;

    if (e.topic == "wellness.vitals") {
        auto hr = getInt(e, "hr");
        auto spo2 = getInt(e, "spo2");
        auto resp = getInt(e, "resp");
        auto rmssd = getInt(e, "rmssd");
        auto skin = getInt(e, "skinTempC");
        if (!hr || !spo2 || !resp || !rmssd || !skin) return;
        view_.hr = *hr;
        view_.spo2 = *spo2;
        view_.resp = *resp;
        view_.rmssd = *rmssd;
        view_.skinTempC = *skin;
    } else if (e.topic == "wellness.readiness") {
        auto score = getInt(e, "score");
        if (!score) return;
        view_.readiness = *score;
    } else if (e.topic == "wellness.illness") {
        auto score = getInt(e, "score");
        auto state = getInt(e, "state");
        if (!score || !state || *state < 0 || *state > 2) return;
        view_.illnessScore = *score;
        view_.illnessState = *state;
    } else if (e.topic == "wellness.strain") {
        auto core = getInt(e, "coreTempC");
        auto psi = getInt(e, "psi");
        if (!core || !psi) return;
        view_.coreTempC = *core;
        view_.psi = *psi;
    } else if (e.topic == "wellness.fall") {
        if (!getInt(e, "accelMilliG")) return;
        view_.fallActive = true;
    }
    // Any other topic leaves the model unchanged.
}

}  // namespace totem::ui
