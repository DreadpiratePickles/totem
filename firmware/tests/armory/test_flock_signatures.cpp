#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/armory/flock_signatures.hpp"

using namespace totem::armory;

namespace {
std::vector<uint8_t> bytes(const std::string& s) { return {s.begin(), s.end()}; }
}  // namespace

TEST(FlockSignatures, MarkerMatchesCaseInsensitivelyAsSubstring) {
    EXPECT_EQ(matchFlockSsid(bytes("deflock")), Confidence::Possible);
    EXPECT_EQ(matchFlockSsid(bytes("xxDeFlOcKyy")), Confidence::Possible);
}

TEST(FlockSignatures, NonMatchesReturnNullopt) {
    EXPECT_FALSE(matchFlockSsid(bytes("")).has_value());
    EXPECT_FALSE(matchFlockSsid(bytes("HomeNetwork")).has_value());
    EXPECT_FALSE(matchFlockSsid(bytes("defloc")).has_value());  // one short of the needle
}

TEST(FlockSignatures, ShortSsidDoesNotOverread) {
    EXPECT_FALSE(matchFlockSsid({}).has_value());
    EXPECT_FALSE(matchFlockSsid({'d'}).has_value());
    EXPECT_FALSE(matchFlockSsid(bytes("eflock")).has_value());
}

TEST(FlockSignatures, EverySeededPatternIsMarkedUnverified) {
    // Guards the honesty contract: nothing in the table may claim verification until it is
    // characterised against real hardware (which would also update this test).
    for (const auto& p : kFlockSsidPatterns) EXPECT_FALSE(p.verified);
}

TEST(FlockSignatures, OuiConfidenceIsLikely) {
    EXPECT_EQ(kFlockOuiConfidence, Confidence::Likely);
}
