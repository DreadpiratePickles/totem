#include "core/ui/format.hpp"

#include <cmath>

namespace totem::ui {

namespace {
constexpr uint64_t kKb = 1024ull;
constexpr uint64_t kMb = 1024ull * 1024ull;

std::string oneDecimal(uint64_t tenths, const char* unit) {
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + " " + unit;
}
}  // namespace

std::string formatBytes(uint64_t n) {
    if (n < kKb) return std::to_string(n) + " B";
    if (n < kMb) {
        // n*10 cannot overflow here (n < 1 MiB). Round half-up to tenths of a KB.
        uint64_t tenthsKb = (n * 10 + kKb / 2) / kKb;
        if (tenthsKb < 10240) return oneDecimal(tenthsKb, "KB");
        // 1023.95+ KB would print "1024.0 KB"; fall through and show it as MB.
    }
    // Double keeps this overflow-free for the full uint64 range.
    auto tenthsMb = static_cast<uint64_t>(std::floor(static_cast<double>(n) / static_cast<double>(kMb) * 10.0 + 0.5));
    return oneDecimal(tenthsMb, "MB");
}

int rssiBars(int rssi, int maxBars) {
    if (maxBars <= 0) return 0;
    constexpr int kLo = -100;
    constexpr int kHi = -40;
    if (rssi <= kLo) return 0;
    if (rssi >= kHi) return maxBars;
    double frac = static_cast<double>(rssi - kLo) / static_cast<double>(kHi - kLo);
    int bars = static_cast<int>(std::floor(frac * maxBars + 0.5));
    if (bars < 0) bars = 0;
    if (bars > maxBars) bars = maxBars;
    return bars;
}

std::string truncateEllipsis(const std::string& s, size_t maxChars) {
    if (maxChars == 0) return {};
    if (s.size() <= maxChars) return s;
    return s.substr(0, maxChars - 1) + "\xE2\x80\xA6";
}

}  // namespace totem::ui
