#include "core/ui/layout.hpp"

#include <cmath>

namespace totem::ui {

std::vector<GridCell> gridCells(int screenW, int margin, int gap, int cols) {
    std::vector<GridCell> cells;
    if (cols <= 0) return cells;
    int w = (screenW - 2 * margin - (cols - 1) * gap) / cols;
    if (w < 0) w = 0;
    cells.reserve(static_cast<size_t>(cols));
    for (int i = 0; i < cols; ++i) cells.push_back({margin + i * (w + gap), w});
    return cells;
}

int barFillPx(uint64_t value, uint64_t max, int trackPx) {
    if (max == 0 || trackPx <= 0) return 0;
    if (value >= max) return trackPx;
    double px = static_cast<double>(value) / static_cast<double>(max) * trackPx;
    int fill = static_cast<int>(std::floor(px + 0.5));
    if (fill < 0) fill = 0;
    if (fill > trackPx) fill = trackPx;
    return fill;
}

}  // namespace totem::ui
