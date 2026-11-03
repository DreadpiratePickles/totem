#pragma once
// LVGL-free text formatters shared by the screens/components. Pure, deterministic,
// bounds-safe on every edge -- no allocation beyond the returned string.
#include <cstddef>
#include <cstdint>
#include <string>

namespace totem::ui {

// Human-readable byte count. Binary units (1 KB = 1024 B).
//   n < 1024                 -> "N B"      (exact integer, e.g. "0 B", "900 B")
//   1024 <= n < 1 MiB        -> "X.X KB"   (one decimal)
//   n >= 1 MiB               -> "X.X MB"   (one decimal; no GB tier, so huge values
//                                           render as e.g. "17592186044416.0 MB")
// Rounding is round-half-up to one decimal place. A value that would round up to
// "1024.0 KB" is promoted to "1.0 MB" so the label never shows 1024 KB.
// Examples: 1024 -> "1.0 KB", 1536000 -> "1.5 MB", 2*1024*1024 -> "2.0 MB".
std::string formatBytes(uint64_t n);

// Map RSSI (dBm) linearly onto 0..maxBars. rssi is clamped to [-100, -40]:
// -100 or weaker -> 0, -40 or stronger -> maxBars. maxBars <= 0 -> 0.
// Monotonic non-decreasing in rssi.
int rssiBars(int rssi, int maxBars);

// Fit s into a budget of maxChars characters. If s.size() <= maxChars return s unchanged;
// otherwise return the first (maxChars-1) chars followed by the ellipsis U+2026 (counted
// as ONE char, though it is 3 UTF-8 bytes in the result). maxChars == 0 -> "".
// Input is measured in bytes (fine for the ASCII labels the UI uses).
std::string truncateEllipsis(const std::string& s, size_t maxChars);

}  // namespace totem::ui
