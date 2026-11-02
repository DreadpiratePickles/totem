#include "boards/sim/sim_board.hpp"

#include <algorithm>
#include <chrono>

namespace totem::boards {

SimBoard::SimBoard() { display_.fb.assign(static_cast<size_t>(kWidth) * kHeight, 0); }

uint64_t SimBoard::Clock::now_ms() {
    using namespace std::chrono;
    return static_cast<uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void SimBoard::Display::flush(const uint16_t* px, int x, int y, int w, int h) {
    if (!px || w <= 0 || h <= 0) return;
    // Clip the rectangle to the panel; source stride stays w.
    const int x0 = std::max(x, 0), y0 = std::max(y, 0);
    const int x1 = std::min(x + w, kWidth), y1 = std::min(y + h, kHeight);
    if (x0 >= x1 || y0 >= y1) return;
    for (int row = y0; row < y1; ++row) {
        const uint16_t* src = px + static_cast<size_t>(row - y) * w + (x0 - x);
        uint16_t* dst = fb.data() + static_cast<size_t>(row) * kWidth + x0;
        std::copy(src, src + (x1 - x0), dst);
    }
}

std::optional<Point> SimBoard::Touch::poll() {
    auto p = pending;
    pending.reset();
    return p;
}

int SimBoard::Crown::takeDelta() {
    int d = delta;
    delta = 0;
    return d;
}

bool SimBoard::Crown::takePressed() {
    bool p = pressed;
    pressed = false;
    return p;
}

}  // namespace totem::boards
