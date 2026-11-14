#include <gtest/gtest.h>

#include <map>

#include "core/drivers/rv3028.hpp"
#include "core/drivers/tca6408.hpp"
#include "core/drivers/tmp117.hpp"
#include "core/drivers/veml6035.hpp"
#include "core/features/audit_features.hpp"

using namespace totem::drivers;

namespace {

class MockBus : public RegisterBus {
public:
    bool write(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) override {
        for (size_t i = 0; i < len; ++i) mem_[(addr << 8) | (reg + i)] = data[i];
        return true;
    }
    bool read(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) override {
        for (size_t i = 0; i < len; ++i) {
            auto it = mem_.find((addr << 8) | (reg + i));
            data[i] = it == mem_.end() ? 0 : it->second;
        }
        return true;
    }
    uint8_t at(uint8_t addr, uint8_t reg) const {
        auto it = mem_.find((addr << 8) | reg);
        return it == mem_.end() ? 0 : it->second;
    }

private:
    std::map<int, uint8_t> mem_;
};

}  // namespace

TEST(Rv3028, RoundTripsBcdTimeAndClearsTheTamperFlag) {
    MockBus bus;
    Rv3028 rtc(bus);
    RtcTime in;
    in.second = 7;
    in.minute = 59;
    in.hour = 23;
    in.day = 14;
    in.month = 11;
    in.year = 2026;
    ASSERT_TRUE(rtc.writeTime(in));
    RtcTime out;
    ASSERT_TRUE(rtc.readTime(out));
    EXPECT_EQ(out.hour, 23);
    EXPECT_EQ(out.year, 2026);
    ASSERT_TRUE(bus.write8(Rv3028::kAddr, Rv3028::kRegStatus, Rv3028::kEvf));
    bool flag = false;
    ASSERT_TRUE(rtc.eventFlag(flag));
    EXPECT_TRUE(flag);
    ASSERT_TRUE(rtc.clearEventFlag());
    EXPECT_EQ(bus.at(Rv3028::kAddr, Rv3028::kRegStatus) & Rv3028::kEvf, 0);
}

TEST(Veml6035, CountsBecomeLuxAndThenBrightness) {
    MockBus bus;
    ASSERT_TRUE(bus.write8(Veml6035::kAddr, Veml6035::kCmdAls, 0x10));
    ASSERT_TRUE(bus.write8(Veml6035::kAddr, Veml6035::kCmdAls + 1, 0x00));
    Veml6035 als(bus);
    uint16_t counts = 0;
    ASSERT_TRUE(als.readAls(counts));
    EXPECT_EQ(counts, 16u);
    const int level = totem::features::brightnessFromLux(Veml6035::luxFromCounts(counts));
    EXPECT_GE(level, 8);
    EXPECT_LE(level, 255);
}

TEST(Tmp117, RawIsOneOverOneTwentyEightCelsius) {
    EXPECT_NEAR(Tmp117::celsiusFromRaw(128 * 37), 37.f, 0.01f);
    MockBus bus;
    ASSERT_TRUE(bus.write8(Tmp117::kAddrSkin, Tmp117::kRegTemp, 0x0C));
    ASSERT_TRUE(bus.write8(Tmp117::kAddrSkin, Tmp117::kRegTemp + 1, 0x80));
    Tmp117 skin(bus, Tmp117::kAddrSkin);
    float c = 0;
    ASSERT_TRUE(skin.readCelsius(c));
    EXPECT_NEAR(c, 25.f, 0.01f);
}

TEST(Tca6408, ResetsIdleHighAndHapticsIdleLow) {
    MockBus bus;
    Tca6408 io(bus);
    ASSERT_TRUE(io.configureOutputs());
    EXPECT_NE(bus.at(Tca6408::kAddr, Tca6408::kRegOutput) & Tca6408::kLoraReset, 0);
    EXPECT_EQ(bus.at(Tca6408::kAddr, Tca6408::kRegOutput) & Tca6408::kHapticEn, 0);
    ASSERT_TRUE(io.set(Tca6408::kHapticEn, true));
    EXPECT_NE(bus.at(Tca6408::kAddr, Tca6408::kRegOutput) & Tca6408::kHapticEn, 0);
}
