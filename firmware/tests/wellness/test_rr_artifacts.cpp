#include <gtest/gtest.h>

#include <numeric>
#include <vector>

#include "core/wellness/rr_artifacts.hpp"

using namespace totem::wellness::rr;

namespace {
// 32 clean beats, ~800 ms with small natural variability.
std::vector<double> cleanSeries() {
    const double pat[8] = {800, 812, 795, 805, 790, 810, 802, 798};
    std::vector<double> v;
    for (int i = 0; i < 32; ++i) v.push_back(pat[i % 8]);
    return v;
}
double sum(const std::vector<double>& v) { return std::accumulate(v.begin(), v.end(), 0.0); }
}  // namespace

// The expected class counts below were cross-checked against NeuroKit2's _find_artifacts
// (signal_fixpeaks, Lipponen & Tarvainen 2019) on the same series.

TEST(RrArtifacts, CleanSeriesIsUntouched) {
    ArtifactCounts c;
    const auto in = cleanSeries();
    EXPECT_EQ(correctIntervals(in, &c), in);
    EXPECT_EQ(c.total(), 0);
}

TEST(RrArtifacts, TooShortIsReturnedUnchanged) {
    ArtifactCounts c;
    const std::vector<double> in = {800, 2400, 790, 810};
    EXPECT_EQ(correctIntervals(in, &c), in);
    EXPECT_EQ(c.total(), 0);
}

TEST(RrArtifacts, MissedBeatIsSplitInTwo) {
    auto in = cleanSeries();
    in[12] += in[13];  // 790 + 810: one beat was not detected
    in.erase(in.begin() + 13);
    ArtifactCounts c;
    const auto out = correctIntervals(in, &c);
    EXPECT_EQ(c.missed, 1);
    EXPECT_EQ(c.total(), 1);
    auto expected = cleanSeries();
    expected[12] = 800;
    expected[13] = 800;  // 1600 split into two equal halves
    EXPECT_EQ(out, expected);
    EXPECT_DOUBLE_EQ(sum(out), sum(in));  // total time conserved
}

TEST(RrArtifacts, ExtraBeatIsMergedBack) {
    auto in = cleanSeries();
    in[12] = 395;  // one 790 ms interval detected as two beats
    in.insert(in.begin() + 13, 395);
    ArtifactCounts c;
    const auto out = correctIntervals(in, &c);
    EXPECT_EQ(c.extra, 1);
    EXPECT_EQ(out, cleanSeries());
}

TEST(RrArtifacts, EctopicBeatPairIsReplacedByLocalMean) {
    auto in = cleanSeries();
    in[12] = 560;   // premature beat
    in[13] = 1040;  // compensatory pause
    ArtifactCounts c;
    const auto out = correctIntervals(in, &c);
    EXPECT_EQ(c.ectopic, 1);
    EXPECT_EQ(c.longshort, 1);
    EXPECT_DOUBLE_EQ(out[12], 800.0);
    EXPECT_DOUBLE_EQ(out[13], 800.0);
    EXPECT_DOUBLE_EQ(sum(out), sum(in));
}

TEST(RrArtifacts, DeterministicAndSizeSafe) {
    auto in = cleanSeries();
    in[5] = 1600;
    EXPECT_EQ(correctIntervals(in), correctIntervals(in));
    // Artefact in the last / first positions must not read out of range.
    auto edge = cleanSeries();
    edge.back() = 2400;
    edge.front() = 200;
    const auto out = correctIntervals(edge);
    EXPECT_FALSE(out.empty());
    // A perfectly regular window has a zero rolling threshold: nothing is classified.
    ArtifactCounts c;
    correctIntervals(std::vector<double>(40, 800.0), &c);
    EXPECT_EQ(c.total(), 0);
}
