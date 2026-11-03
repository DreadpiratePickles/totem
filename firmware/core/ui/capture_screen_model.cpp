#include "core/ui/capture_screen_model.hpp"

#include <cstdint>
#include <limits>
#include <optional>

namespace totem::ui {

namespace {

constexpr int64_t kIntMax = std::numeric_limits<int>::max();

// A non-negative int64 payload field that fits an int.
std::optional<int> getCount(const ferrum::Event& e, const char* key) {
    const ferrum::Value* v = e.data.get(key);
    if (!v || !v->is<int64_t>()) return std::nullopt;
    const int64_t n = v->as<int64_t>();
    if (n < 0 || n > kIntMax) return std::nullopt;
    return static_cast<int>(n);
}

}  // namespace

void CaptureScreenModel::onEvent(const ferrum::Event& e) {
    if (!e.data.is<ferrum::Value::Map>()) return;

    if (e.topic == "capture.state") {
        const ferrum::Value* cap = e.data.get("capturing");
        auto band = getCount(e, "band");
        auto channel = getCount(e, "channel");
        auto frames = getCount(e, "frames");
        auto bytes = getCount(e, "bytes");
        if (!cap || !cap->is<bool>() || !band || !channel || !frames || !bytes) return;
        view_.capturing = cap->as<bool>();
        view_.band = *band;
        view_.channel = *channel;
        view_.frames = *frames;
        view_.bytes = *bytes;
    } else if (e.topic == "capture.exported") {
        auto bytes = getCount(e, "bytes");
        if (!bytes) return;
        view_.exported = true;
        view_.lastPcapBytes = *bytes;
    }
    // Any other topic leaves the model unchanged.
}

}  // namespace totem::ui
