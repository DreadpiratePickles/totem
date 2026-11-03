#include <gtest/gtest.h>

#include "core/capture/sim_capture_source.hpp"

using namespace totem::capture;

TEST(SimCaptureSource, InjectsAndDrainsFifo) {
    SimCaptureSource src;
    src.inject(CapturedFrame{Band::Wifi24, 6, -40, 1000, {1, 2, 3}});
    src.inject(CapturedFrame{Band::Ble, 37, -60, 2000, {9}});

    std::vector<CapturedFrame> out;
    src.poll(out);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].band, Band::Wifi24);
    EXPECT_EQ(out[0].channel, 6);
    EXPECT_EQ(out[0].rssi, -40);
    EXPECT_EQ(out[0].t_us, 1000u);
    EXPECT_EQ(out[0].bytes, (std::vector<uint8_t>{1, 2, 3}));
    EXPECT_EQ(out[1].band, Band::Ble);
    EXPECT_EQ(out[1].channel, 37);
    EXPECT_EQ(out[1].rssi, -60);
    EXPECT_EQ(out[1].t_us, 2000u);
    EXPECT_EQ(out[1].bytes, (std::vector<uint8_t>{9}));

    std::vector<CapturedFrame> again;
    src.poll(again);
    EXPECT_TRUE(again.empty());
}
