#include "core/ui/watch_face.hpp"

#include <cstdint>

namespace totem::ui {

void WatchFace::onEvent(const ferrum::Event& e) {
    if (e.topic == "time.tick") {
        if (e.data.is<std::string>()) model_.timeHHMM = e.data.as<std::string>();
    } else if (e.topic == "power.profile") {
        if (e.data.is<std::string>()) model_.profileName = e.data.as<std::string>();
    } else if (e.topic == "power.hours") {
        // Additive: never breaks the two asserted mappings above.
        if (e.data.is<int64_t>()) model_.hoursLeft = static_cast<int>(e.data.as<int64_t>());
    } else if (e.topic == "power.battery") {
        if (e.data.is<int64_t>()) model_.batteryPct = static_cast<int>(e.data.as<int64_t>());
    }
}

}  // namespace totem::ui
