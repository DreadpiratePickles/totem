#include "core/wellness/illness_radar.hpp"

#include <algorithm>
#include <cmath>

namespace totem::wellness {

namespace {

// Linear ramp: 0 at x<=0, 1 at x>=full, clamped to [0,1].
double ramp(double x, double full) {
    if (!(x > 0.0)) return 0.0;
    return std::min(1.0, x / full);
}

// Effective SD: the wearer's own baseline SD when it exceeds the physiological floor, else the
// floor (which also covers the kNotReadySd sentinel and prevents division blow-up).
double effectiveSd(double sd, double floor) { return (sd > floor) ? sd : floor; }

// Adverse z-score contribution. `deviation` is the adverse drift (positive = worse); 0 if the
// baseline channel was never seeded or the live value is invalid.
double zContribution(int baseline, double deviation, double sd, double floor, double zFull) {
    if (baseline == PersonalBaseline::kNotReady) return 0.0;
    const double z = deviation / effectiveSd(sd, floor);
    return ramp(z, zFull);
}

}  // namespace

void IllnessRadar::update(const PersonalBaseline& baseline, int hr, int rmssd, int skinTempC,
                          int respiration) {
    if (!baseline.ready()) {
        score_ = 0;
        return;
    }

    // Adverse direction: HR / temp / respiration rising, HRV falling. Negative live = invalid -> 0.
    const double cHr = hr < 0 ? 0.0
                              : zContribution(baseline.restingHr(), hr - baseline.restingHr(),
                                              baseline.restingHrSd(), kFloorHr, kZFull);
    const double cTemp =
        skinTempC < 0 ? 0.0
                      : zContribution(baseline.skinTempC(), skinTempC - baseline.skinTempC(),
                                      baseline.skinTempSd(), kFloorTemp, kZFull);
    const double cResp =
        respiration < 0 ? 0.0
                        : zContribution(baseline.respiration(), respiration - baseline.respiration(),
                                        baseline.respirationSd(), kFloorResp, kZFull);
    const double cHrv = rmssd < 0 ? 0.0
                                  : zContribution(baseline.hrv(), baseline.hrv() - rmssd,
                                                  baseline.hrvSd(), kFloorHrv, kZFull);

    const double mean =
        kWeightHr * cHr + kWeightHrv * cHrv + kWeightTemp * cTemp + kWeightResp * cResp;
    score_ = std::clamp(static_cast<int>(std::lround(100.0 * mean)), 0, 100);
}

IllnessState IllnessRadar::state() const {
    if (score_ >= kElevatedScore) return IllnessState::Elevated;
    if (score_ >= kWatchScore) return IllnessState::Watch;
    return IllnessState::Normal;
}

IllnessTrend::Z IllnessTrend::accumulate_(const NightSummary& night) {
    const Z z = base_.adverseZ(night);
    for (std::size_t i = 0; i < kNightChannels; ++i)
        s_[i] = std::clamp(s_[i] + z[i] - kSlack, 0.0, kCusumCap);
    return z;
}

void IllnessTrend::learn_(const NightSummary& night, bool ill) {
    if (ill && freezeNights_ < kMaxFreezeNights) {
        ++freezeNights_;  // illness flagged: do not let it become the new normal
        lastFrozen_ = true;
    } else {
        base_.update(night);
        lastFrozen_ = false;
        if (!ill) freezeNights_ = 0;
    }
}

void IllnessTrend::onNight(const NightSummary& night) {
    const Z z = accumulate_(night);
    bool ill = false;
    int joint = 0;
    for (std::size_t i = 0; i < kNightChannels; ++i) {
        if (z[i] >= kFreezeZ) ill = true;
        if (z[i] >= kFreezeJointZ) ++joint;
        if (s_[i] >= kAlarmH && z[i] > kSlack) ill = true;
    }
    learn_(night, ill || joint >= kFreezeJointChannels);
}

void IllnessTrend::onNight(const NightSummary& night, IllnessState state) {
    accumulate_(night);
    learn_(night, state != IllnessState::Normal);
}

bool IllnessTrend::alarm() const {
    for (double v : s_)
        if (v >= kAlarmH) return true;
    return false;
}

void IllnessTrend::reset() {
    base_.reset();
    s_ = {};
    freezeNights_ = 0;
    lastFrozen_ = false;
}

}  // namespace totem::wellness
