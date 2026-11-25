#include "core/wellness/rr_artifacts.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace totem::wellness::rr {

namespace {

constexpr double kC1 = 0.13;
constexpr double kC2 = 0.17;
constexpr double kAlpha = 5.2;
constexpr std::size_t kThresholdWindow = 91;
constexpr std::size_t kMedianWindow = 11;
const double kNan = std::numeric_limits<double>::quiet_NaN();

// Centered rolling window [i - half, i + half] clipped to the series (pandas min_periods = 1).
std::pair<std::size_t, std::size_t> windowAround(std::size_t i, std::size_t n, std::size_t width) {
    const std::size_t half = (width - 1) / 2;
    const std::size_t lo = i > half ? i - half : 0;
    const std::size_t hi = std::min(n - 1, i + half);
    return {lo, hi};
}

// Linear-interpolated quantile of an already sorted, non-empty vector (pandas default).
double quantileSorted(const std::vector<double>& v, double q) {
    const double pos = q * static_cast<double>(v.size() - 1);
    const std::size_t lo = static_cast<std::size_t>(std::floor(pos));
    const std::size_t hi = std::min(v.size() - 1, lo + 1);
    return v[lo] + (pos - static_cast<double>(lo)) * (v[hi] - v[lo]);
}

// th = alpha * (Q3 - Q1) / 2 of |signal| over a centered rolling window.
std::vector<double> threshold(const std::vector<double>& sig) {
    const std::size_t n = sig.size();
    std::vector<double> th(n);
    std::vector<double> w;
    for (std::size_t i = 0; i < n; ++i) {
        const auto [lo, hi] = windowAround(i, n, kThresholdWindow);
        w.clear();
        for (std::size_t k = lo; k <= hi; ++k) w.push_back(std::fabs(sig[k]));
        std::sort(w.begin(), w.end());
        th[i] = kAlpha * ((quantileSorted(w, 0.75) - quantileSorted(w, 0.25)) / 2.0);
    }
    return th;
}

double medianOf(std::vector<double>& w) {
    std::sort(w.begin(), w.end());
    const std::size_t m = w.size();
    return (m % 2 == 1) ? w[m / 2] : 0.5 * (w[m / 2 - 1] + w[m / 2]);
}

// NaN-propagating min / max (numpy semantics).
double nmax(double a, double b) { return (std::isnan(a) || std::isnan(b)) ? kNan : std::max(a, b); }
double nmin(double a, double b) { return (std::isnan(a) || std::isnan(b)) ? kNan : std::min(a, b); }

// numpy "reflect" padding index (no edge repeat).
std::size_t reflect(long i, std::size_t n) {
    const long last = static_cast<long>(n) - 1;
    if (i < 0) i = -i;
    if (i > last) i = 2 * last - i;
    return static_cast<std::size_t>(i);
}

enum Action : unsigned char { kNone = 0, kLongShort, kEctopic, kMissed, kExtra };

}  // namespace

std::vector<double> correctIntervals(const std::vector<double>& intervalsMs, ArtifactCounts* counts) {
    if (counts) *counts = ArtifactCounts{};
    if (intervalsMs.size() < kMinIntervals) return intervalsMs;

    // rr[0] is a placeholder (the mean of the rest), as in NeuroKit2, so rr has one element per beat.
    const std::size_t n = intervalsMs.size() + 1;
    std::vector<double> rr(n);
    double mean = 0.0;
    for (double v : intervalsMs) mean += v;
    mean /= static_cast<double>(intervalsMs.size());
    rr[0] = mean;
    for (std::size_t k = 1; k < n; ++k) rr[k] = intervalsMs[k - 1];

    // dRR series, normalised by its rolling threshold.
    std::vector<double> drrs(n, 0.0);
    for (std::size_t k = 1; k < n; ++k) drrs[k] = rr[k] - rr[k - 1];
    {
        double m = 0.0;
        for (std::size_t k = 1; k < n; ++k) m += drrs[k];
        drrs[0] = m / static_cast<double>(n - 1);
    }
    const std::vector<double> th1 = threshold(drrs);
    for (std::size_t k = 0; k < n; ++k) drrs[k] = (th1[k] != 0.0) ? drrs[k] / th1[k] : kNan;

    // Subspaces s12 and s22 (reflect-padded neighbours).
    std::vector<double> s12(n, 0.0), s22(n, 0.0);
    for (std::size_t d = 0; d < n; ++d) {
        const long ld = static_cast<long>(d);
        const double dm1 = drrs[reflect(ld - 1, n)], dp1 = drrs[reflect(ld + 1, n)],
                     dp2 = drrs[reflect(ld + 2, n)];
        if (drrs[d] > 0.0) s12[d] = nmax(dm1, dp1);
        else if (drrs[d] < 0.0) s12[d] = nmin(dm1, dp1);
        if (drrs[d] >= 0.0) s22[d] = nmin(dp1, dp2);
        else if (drrs[d] < 0.0) s22[d] = nmax(dp1, dp2);
    }

    // mRR: deviation from the rolling median (negative deviations doubled), normalised.
    std::vector<double> medrr(n), mrrs(n);
    std::vector<double> w;
    for (std::size_t i = 0; i < n; ++i) {
        const auto [lo, hi] = windowAround(i, n, kMedianWindow);
        w.assign(rr.begin() + static_cast<long>(lo), rr.begin() + static_cast<long>(hi) + 1);
        medrr[i] = medianOf(w);
        mrrs[i] = rr[i] - medrr[i];
        if (mrrs[i] < 0.0) mrrs[i] *= 2.0;
    }
    const std::vector<double> th2 = threshold(mrrs);
    for (std::size_t k = 0; k < n; ++k) mrrs[k] = (th2[k] != 0.0) ? mrrs[k] / th2[k] : kNan;

    // Classification (Lipponen & Tarvainen 2019, Fig. 1). Comparisons against NaN are false, which
    // reproduces the NeuroKit2 behaviour for a zero threshold.
    std::vector<unsigned char> action(n, kNone);
    ArtifactCounts c;
    auto mark = [&](std::size_t j, Action a) { action[j] = std::max<unsigned char>(action[j], a); };

    std::size_t i = 0;
    while (i + 2 < n) {
        if (std::fabs(drrs[i]) <= 1.0) {
            ++i;
            continue;
        }
        const bool eq1 = drrs[i] > 1.0 && s12[i] < (-kC1 * drrs[i] - kC2);
        const bool eq2 = drrs[i] < -1.0 && s12[i] > (-kC1 * drrs[i] + kC2);
        if (eq1 || eq2) {
            ++c.ectopic;
            mark(i, kEctopic);
            ++i;
            continue;
        }
        std::size_t cand[2] = {i, 0};
        std::size_t nc = 1;
        if (std::fabs(drrs[i + 1]) < std::fabs(drrs[i + 2])) cand[nc++] = i + 1;
        for (std::size_t ci = 0; ci < nc; ++ci) {
            const std::size_t j = cand[ci];
            const bool eq3 = drrs[j] > 1.0 && s22[j] < -1.0;  // long
            const bool eq4 = std::fabs(mrrs[j]) > 3.0;        // long or short
            const bool eq5 = drrs[j] < -1.0 && s22[j] > 1.0;  // short
            if (!(eq3 || eq4 || eq5)) {
                ++i;
                continue;
            }
            const bool eq6 = std::fabs(rr[j] / 2.0 - medrr[j]) < th2[j];            // missed
            const bool eq7 = std::fabs(rr[j] + rr[j + 1] - medrr[j]) < th2[j];       // extra
            if (eq5 && eq7) {
                ++c.extra;
                mark(j, kExtra);
            } else if (eq3 && eq6) {
                ++c.missed;
                mark(j, kMissed);
            } else {
                ++c.longshort;
                mark(j, kLongShort);
            }
            ++i;
        }
    }
    if (counts) *counts = c;

    // Correction: one left-to-right pass over the original indices; total time is conserved.
    std::vector<double> out;
    out.reserve(n + 4);
    std::size_t k = 1;  // index 0 is the placeholder
    while (k < n) {
        const unsigned char a = action[k];
        if (a == kExtra && k + 1 < n) {
            out.push_back(rr[k] + rr[k + 1]);
            k += 2;
        } else if ((a == kEctopic || a == kLongShort) && k > 1 && k + 1 < n) {
            const double m = 0.5 * (rr[k] + rr[k + 1]);
            out.push_back(m);
            out.push_back(m);
            k += 2;
        } else if (a == kMissed && k > 1) {
            out.push_back(rr[k] / 2.0);
            out.push_back(rr[k] / 2.0);
            ++k;
        } else {
            out.push_back(rr[k]);
            ++k;
        }
    }
    return out;
}

}  // namespace totem::wellness::rr
