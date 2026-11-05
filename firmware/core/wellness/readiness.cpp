#include "core/wellness/readiness.hpp"

#include <algorithm>
#include <cmath>

namespace totem::wellness {

namespace {
double clamp100(double v) { return std::clamp(v, 0.0, 100.0); }
// Effective SD: the wearer's own baseline SD when above the floor, else the floor (covers the
// kNotReadySd sentinel and prevents division blow-up).
double effSd(double sd, double floor) { return (sd > floor) ? sd : floor; }
}  // namespace

int ReadinessScore::compute(const PersonalBaseline& baseline, int restingHr, int rmssd,
                            int skinTempC) const {
    if (!baseline.ready()) return kWarmingUp;
    const int bHr = baseline.restingHr();
    const int bHrv = baseline.hrv();
    const int bTemp = baseline.skinTempC();
    if (bHr == PersonalBaseline::kNotReady || bHrv == PersonalBaseline::kNotReady ||
        bTemp == PersonalBaseline::kNotReady)
        return kWarmingUp;

    // Deviations in personal-SD units (floored), so the score adapts to the wearer's variability.
    const double zHr = (static_cast<double>(restingHr) - bHr) / effSd(baseline.restingHrSd(), kFloorHr);
    const double zHrv = (static_cast<double>(rmssd) - bHrv) / effSd(baseline.hrvSd(), kFloorHrv);
    const double zTemp =
        (static_cast<double>(skinTempC) - bTemp) / effSd(baseline.skinTempSd(), kFloorTemp);

    const double hrScore = clamp100(50.0 - zHr * kZGain);     // higher HR -> lower
    const double hrvScore = clamp100(50.0 + zHrv * kZGain);   // higher HRV -> higher
    const double tempScore = clamp100(100.0 - std::fabs(zTemp) * kZGain);  // closer -> higher

    const double total = kHrvWeight * hrvScore + kHrWeight * hrScore + kTempWeight * tempScore;
    return static_cast<int>(std::lround(clamp100(total)));
}

}  // namespace totem::wellness
