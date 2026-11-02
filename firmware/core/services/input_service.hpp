#pragma once
// Input service: fuses the board's crown + touch (the built-in source) with any number
// of extra IInputSource plugins and publishes every UiEvent on the bus topic "ui.input".
//
// Payload: ferrum::Value::Map { "kind", "delta", "x", "y" }, all int64_t
// ("kind" is the UiEvent::Kind value).
//
// Ordering within one tick(): crown (rotate, then press), then touch, then each added
// source in registration order (each in its own internal order).
//
// Note: ITouch::poll() is edge-style (a touch is reported once), so one Touch event is
// published per reported touch.

#include <vector>

#include "core/bus/bus.hpp"
#include "core/hal/input_source.hpp"
#include "core/services/service.hpp"

namespace totem {

class InputService final : public Service {
public:
    const char* name() override { return "input"; }
    // Stores the bus and board. tick() before start() is a safe no-op.
    void start(ServiceContext& ctx) override;

    // Register an additional input source (EMG, voice, ...). Non-owning: the caller keeps
    // the source alive for as long as this service ticks. Null pointers are ignored.
    void addSource(hal::IInputSource* src);

    // Poll all sources and publish the resulting events on "ui.input".
    void tick();

private:
    void publish(const UiEvent& ev);

    ferrum::Bus* bus_ = nullptr;
    hal::IBoard* board_ = nullptr;
    std::vector<hal::IInputSource*> sources_;
};

}  // namespace totem
