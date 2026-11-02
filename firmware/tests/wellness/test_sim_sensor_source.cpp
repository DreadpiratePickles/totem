#include <gtest/gtest.h>

#include <vector>

#include "core/wellness/sim_sensor_source.hpp"

using namespace totem::wellness;

TEST(SimSensorSource, InjectsAndDrainsFifo) {
    SimSensorSource src;
    src.inject(SensorChannel::HeartRate, 72, 1);
    src.inject(SensorChannel::SkinTempC, 3650, 2);
    src.inject(SensorChannel::AccelMagMilliG, 1000, 3);

    std::vector<SensorSample> out;
    src.poll(out);
    ASSERT_EQ(out.size(), 3u);
    EXPECT_EQ(out[0].channel, SensorChannel::HeartRate);
    EXPECT_EQ(out[0].value, 72);
    EXPECT_EQ(out[0].t_ms, 1u);
    EXPECT_EQ(out[1].channel, SensorChannel::SkinTempC);
    EXPECT_EQ(out[1].value, 3650);
    EXPECT_EQ(out[1].t_ms, 2u);
    EXPECT_EQ(out[2].channel, SensorChannel::AccelMagMilliG);
    EXPECT_EQ(out[2].value, 1000);
    EXPECT_EQ(out[2].t_ms, 3u);

    std::vector<SensorSample> again;
    src.poll(again);
    EXPECT_TRUE(again.empty());
}
