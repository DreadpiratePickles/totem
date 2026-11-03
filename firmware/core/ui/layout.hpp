#pragma once
// LVGL-free layout math shared by the screens/components. Pure integer geometry.
#include <cstdint>
#include <vector>

namespace totem::ui {

struct GridCell {
    int x;  // left edge, px
    int w;  // width, px
};

// `cols` equal-width cells across screenW with `margin` on both sides and `gap` between.
//   w    = (screenW - 2*margin - (cols-1)*gap) / cols     (integer division, clamped >= 0)
//   x[i] = margin + i*(w + gap)
// The last cell's right edge is <= screenW - margin (integer truncation only shrinks w).
// cols <= 0 -> empty vector.
std::vector<GridCell> gridCells(int screenW, int margin, int gap, int cols);

// Filled pixels of a progress bar: round(value/max * trackPx), clamped to [0, trackPx].
// max == 0 or trackPx <= 0 -> 0; value >= max -> trackPx.
int barFillPx(uint64_t value, uint64_t max, int trackPx);

}  // namespace totem::ui
