#pragma once

// RR-interval artefact classification and correction ahead of RMSSD / SDNN.
//
// Algorithm: Lipponen JA, Tarvainen MP. "A robust algorithm for heart rate variability time series
// artefact correction using novel beat classification." J Med Eng Technol 2019;43(3):173-181,
// doi:10.1080/03091902.2019.1640306. It labels each beat as normal, ectopic, long/short, missed
// (false negative) or extra (false positive) from the successive-difference series (dRR) and the
// deviation from a running median (mRR), using the paper's decision boundaries.
//
// This is a C++ port of the open implementation in NeuroKit2 (signal_fixpeaks, method "kubios",
// _find_artifacts / _correct_artifacts):
// https://github.com/neuropsychology/NeuroKit/blob/master/neurokit2/signal/signal_fixpeaks.py
// Constants (from that implementation): c1 = 0.13, c2 = 0.17, alpha = 5.2, threshold window = 91
// beats (centered, rolling Q1/Q3 of |series|), median-filter order = 11 (centered).
// A rolling threshold of exactly 0 (e.g. a perfectly regular window) disables classification for
// that term, exactly as NeuroKit2's NaN handling does.
//
// Differences from NeuroKit2 (deliberate, for a deterministic firmware pass):
//   * the series is RR intervals in ms (NeuroKit2 uses peak positions); the placeholder first
//     interval is the mean of the rest, as there;
//   * one detection pass, no iteration;
//   * correction is a single left-to-right pass over the ORIGINAL indices (NeuroKit2 applies the
//     classes sequentially with index shifting); every correction conserves total time:
//       extra beat      : the two intervals around it are merged into their sum
//       missed beat     : the long interval is split into two equal halves
//       ectopic/long-short : the interval and its successor are each replaced by their mean
//     Beats within the first two or last intervals of a series are classified but not corrected
//     (NeuroKit2's index-validity rule).
// Input shorter than kMinIntervals is returned unchanged.

#include <cstddef>
#include <vector>

namespace totem::wellness::rr {

constexpr std::size_t kMinIntervals = 5;

struct ArtifactCounts {
    int ectopic = 0;
    int missed = 0;
    int extra = 0;
    int longshort = 0;
    int total() const { return ectopic + missed + extra + longshort; }
};

// Classify and correct a run of CONSECUTIVE-beat RR intervals (ms). Returns the corrected series;
// if `counts` is non-null it receives the number of beats of each class detected.
std::vector<double> correctIntervals(const std::vector<double>& intervalsMs,
                                     ArtifactCounts* counts = nullptr);

}  // namespace totem::wellness::rr
