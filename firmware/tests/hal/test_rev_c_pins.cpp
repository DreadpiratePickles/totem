#include <gtest/gtest.h>

#include "core/hal/rev_c_pins.hpp"

using totem::hal::revc::canWakeFromDeepSleep;
using totem::hal::revc::isNoPullup;
using namespace totem::hal::revc;

TEST(RevCPins, StrapPinsRejectPullups) {
    EXPECT_TRUE(isNoPullup(kGpioNfcIrq));
    EXPECT_TRUE(isNoPullup(kGpioStrapVddSpi));
    EXPECT_TRUE(isNoPullup(kGpioStrapBoot));
    // BOOT (GPIO0) is the one strap pin that is supposed to be pulled up.
    EXPECT_FALSE(isNoPullup(kGpioBoot));
}

TEST(RevCPins, DeepSleepWakePinsAreRtcCapable) {
    for (int g : kWakeGpios) EXPECT_TRUE(canWakeFromDeepSleep(g)) << g;
    // Storage and NFC selects were moved off the RTC pins on purpose.
    EXPECT_FALSE(canWakeFromDeepSleep(kGpioSdCs));
    EXPECT_FALSE(canWakeFromDeepSleep(kGpioNfcCs));
    EXPECT_EQ(kGpioSharedInt, 17);
    EXPECT_EQ(kGpioImuInt, 21);
    EXPECT_EQ(kGpioNfcIrq, 3);
    EXPECT_EQ(kGpioRtcClock, 15);
    EXPECT_EQ(kGpioLoraBusy, 16);
    EXPECT_EQ(kGpioDispTe, 47);
}

TEST(RevCPins, InterruptsDoNotShareAPin) {
    EXPECT_NE(kGpioSharedInt, kGpioPpgMiso);
    EXPECT_NE(kGpioSharedInt, kGpioImuInt);
    EXPECT_NE(kGpioImuInt, kGpioNfcIrq);
    EXPECT_FALSE(isNoPullup(kGpioSharedInt));
    EXPECT_FALSE(isNoPullup(kGpioImuInt));
}

TEST(RevCPins, OctalPsramPinsStayReserved) {
    for (int g : kPsramGpios) {
        EXPECT_NE(g, kGpioSharedInt);
        EXPECT_NE(g, kGpioPpgCs);
        EXPECT_NE(g, kGpioDispTe);
        EXPECT_NE(g, kGpioSdCs);
    }
}
