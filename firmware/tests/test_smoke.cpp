#include <gtest/gtest.h>

#include "core/version.hpp"

TEST(Smoke, VersionStringIsSet) {
    EXPECT_STREQ(totem::kVersion, "0.0.0-phase0");
}
