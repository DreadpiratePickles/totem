#include "core/services/input_service.hpp"

#include <cstdint>
#include <optional>
#include <utility>

namespace totem {

void InputService::start(ServiceContext& ctx) {
    bus_ = &ctx.bus;
    board_ = &ctx.board;
}

void InputService::addSource(hal::IInputSource* src) {
    if (src) sources_.push_back(src);
}

void InputService::publish(const UiEvent& ev) {
    ferrum::Value::Map m;
    m["kind"] = static_cast<int64_t>(ev.kind);
    m["delta"] = static_cast<int64_t>(ev.delta);
    m["x"] = static_cast<int64_t>(ev.at.x);
    m["y"] = static_cast<int64_t>(ev.at.y);
    bus_->publish(ferrum::Event{"ui.input", ferrum::Value(std::move(m))});
}

void InputService::tick() {
    if (!bus_ || !board_) return;

    // Gather first (built-in source, then plugins), publish after, so a subscriber that
    // reacts synchronously cannot interleave with source polling. Local vector: safe even
    // if a subscriber re-enters tick().
    std::vector<UiEvent> events;

    // Built-in source. Crown first (rotate, then press), then touch.
    hal::ICrown& crown = board_->crown();
    if (int d = crown.takeDelta(); d != 0) {
        events.push_back(UiEvent{UiEvent::CrownRotate, d, Point{0, 0}});
    }
    if (crown.takePressed()) {
        events.push_back(UiEvent{UiEvent::CrownPress, 0, Point{0, 0}});
    }
    if (std::optional<Point> p = board_->touch().poll()) {
        events.push_back(UiEvent{UiEvent::Touch, 0, *p});
    }

    // Additional sources (EMG, voice, ...), after the built-in ones.
    for (hal::IInputSource* s : sources_) s->poll(events);

    for (const UiEvent& ev : events) publish(ev);
}

}  // namespace totem
