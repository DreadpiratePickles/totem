#include <gtest/gtest.h>

#include "core/hal/rev_c_pins.hpp"

using totem::hal::revc::isNoPullup;
using namespace totem::hal::revc;

TEST(RevCPins, StrapPinsRejectPullups) {
    EXPECT_TRUE(isNoPullup(kGpioStrapJtag));
    EXPECT_TRUE(isNoPullup(kGpioStrapVddSpi));
    EXPECT_TRUE(isNoPullup(kGpioStrapBoot));
    // BOOT (GPIO0) is the one strap pin that is supposed to be pulled up.
    EXPECT_FALSE(isNoPullup(kGpioBoot));
}

TEST(RevCPins, InterruptsAreNotOnStrapPins) {
    EXPECT_FALSE(isNoPullup(kGpioSharedInt));
    EXPECT_FALSE(isNoPullup(kGpioPpgMiso));
    EXPECT_FALSE(isNoPullup(kGpioImuInt));
    EXPECT_FALSE(isNoPullup(kGpioTouchInt));
    EXPECT_NE(kGpioSharedInt, kGpioPpgMiso);
}

TEST(RevCPins, OctalPsramPinsStayReserved) {
    for (int g : kPsramGpios) {
        EXPECT_NE(g, kGpioSharedInt);
        EXPECT_NE(g, kGpioPpgCs);
        EXPECT_NE(g, kGpioDispRst);
    }
}
