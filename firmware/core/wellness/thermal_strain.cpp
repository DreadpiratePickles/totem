#include "core/wellness/thermal_strain.hpp"

#include <algorithm>
#include <cmath>

namespace totem::wellness {

namespace {
constexpr double kA = -4.5714;
constexpr double kB = 384.4286;
constexpr double kC = -7887.1;
constexpr double kGamma = 0.000484;
constexpr double kSigma2 = 18.88 * 18.88;  // 18.88 bpm is the standard deviation, not the variance
constexpr double kPsiCtMax = 39.5;
constexpr double kPsiHrMax = 180.0;
}  // namespace

void ThermalStrain::updateHr(int hr_bpm) {
    const double hr = static_cast<double>(hr_bpm);
    hrLast_ = hr_bpm;

    const double ctPred = ct_;
    const double vPred = v_ + kGamma;
    const double h = 2.0 * kA * ctPred + kB;
    const double denom = h * h * vPred + kSigma2;  // >= sigma2 > 0
    const double k = (vPred * h) / denom;
    const double y = hr - (kA * ctPred * ctPred + kB * ctPred + kC);
    const double ctNew = ctPred + k * y;
    const double vNew = (1.0 - k * h) * vPred;

    // Defensive: never let a non-finite value into the state.
    if (std::isfinite(ctNew) && std::isfinite(vNew)) {
        ct_ = ctNew;
        v_ = vNew;
    }
}

void ThermalStrain::setBaselines(double ct0, int restingHr) {
    ct0_ = (std::isfinite(ct0) && ct0 < kPsiCtMax) ? ct0 : kDefaultCt0;
    hr0_ = (restingHr > 0 && restingHr < static_cast<int>(kPsiHrMax)) ? restingHr
                                                                       : kDefaultRestingHr;
}

double ThermalStrain::psi() const {
    const double ctDen = kPsiCtMax - ct0_;   // > 0 by construction
    const double hrDen = kPsiHrMax - hr0_;   // > 0 by construction
    double p = 5.0 * (ct_ - ct0_) / ctDen +
               5.0 * (static_cast<double>(hrLast_) - static_cast<double>(hr0_)) / hrDen;
    if (!std::isfinite(p)) return 0.0;
    return std::clamp(p, 0.0, 10.0);
}

}  // namespace totem::wellness
