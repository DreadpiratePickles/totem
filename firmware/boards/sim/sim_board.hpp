#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "core/hal/hal.hpp"
#include "core/ui/tokens.hpp"

namespace totem::boards {

// Desktop simulated board. Input is driver-injectable (tests, SDL loop);
// the display is an in-RAM RGB565 framebuffer.
class SimBoard final : public hal::IBoard {
public:
    static constexpr int kWidth = 480;
    static constexpr int kHeight = 480;
    // The sim panel size and the design-system panel size are two literals; keep them
    // in lock-step so editing one and not the other fails the build instead of the sim.
    static_assert(kWidth == ui::tokens::kScreenW && kHeight == ui::tokens::kScreenH,
                  "SimBoard panel size must match ui::tokens::kScreenW/kScreenH");

    SimBoard();

    // hal::IBoard
    hal::IClock& clock() override { return clock_; }
    hal::IDisplay& display() override { return display_; }
    hal::ITouch& touch() override { return touch_; }
    hal::ICrown& crown() override { return crown_; }
    hal::IHaptics& haptics() override { return haptics_; }

    // Input injection.
    void injectCrownDelta(int d) { crown_.delta += d; }
    void injectCrownPress() { crown_.pressed = true; }
    void injectTouch(Point p) { touch_.pending = p; }

    // Introspection for the presenter / tests.
    const std::vector<uint16_t>& framebuffer() const { return display_.fb; }
    uint8_t lastHapticEffect() const { return haptics_.last; }

private:
    struct Clock final : hal::IClock {
        uint64_t now_ms() override;
    };
    struct Display final : hal::IDisplay {
        std::vector<uint16_t> fb;
        int width() override { return kWidth; }
        int height() override { return kHeight; }
        void flush(const uint16_t* px, int x, int y, int w, int h) override;
    };
    struct Touch final : hal::ITouch {
        std::optional<Point> pending;
        std::optional<Point> poll() override;
    };
    struct Crown final : hal::ICrown {
        int delta = 0;
        bool pressed = false;
        int takeDelta() override;
        bool takePressed() override;
    };
    struct Haptics final : hal::IHaptics {
        uint8_t last = 0;
        void buzz(uint8_t effect) override { last = effect; }
    };

    Clock clock_;
    Display display_;
    Touch touch_;
    Crown crown_;
    Haptics haptics_;
};

}  // namespace totem::boards
