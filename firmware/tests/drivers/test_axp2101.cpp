#include <gtest/gtest.h>

#include <map>
#include <vector>

#include "core/drivers/axp2101.hpp"

using totem::drivers::Axp2101;
using totem::drivers::RegisterBus;

namespace {

class MockBus : public RegisterBus {
public:
    bool write(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) override {
        if (addr != Axp2101::kAddr || data == nullptr) return false;
        for (size_t i = 0; i < len; ++i) mem_[reg + i] = data[i];
        return true;
    }
    bool read(uint8_t addr, uint8_t reg, uint8_t* data, size_t len) override {
        if (addr != Axp2101::kAddr || data == nullptr) return false;
        for (size_t i = 0; i < len; ++i) data[i] = mem_[reg + i];
        return true;
    }
    uint8_t at(uint8_t reg) const {
        auto it = mem_.find(reg);
        return it == mem_.end() ? 0 : it->second;
    }

private:
    std::map<int, uint8_t> mem_;
};

}  // namespace

TEST(Axp2101, Dcdc4CodeHitsTheDatasheetEnds) {
    EXPECT_EQ(Axp2101::dcdc4Code(500), 0x00);
    EXPECT_EQ(Axp2101::dcdc4Code(1200), 0x46);
    EXPECT_EQ(Axp2101::dcdc4Code(1220), 0x47);
    EXPECT_EQ(Axp2101::dcdc4Code(1800), 0x64);
    EXPECT_EQ(Axp2101::dcdc4Code(1840), 0x66);
}

TEST(Axp2101, BringUpSetsOnePointEightAndLeavesDcdc3Off) {
    MockBus bus;
    Axp2101 pmic(bus);
    ASSERT_TRUE(pmic.bringUpRails());
    EXPECT_EQ(bus.at(Axp2101::kRegDcdc4V), 0x64);
    EXPECT_EQ(bus.at(Axp2101::kRegDcdcOn) & Axp2101::kDcdc4, Axp2101::kDcdc4);
    EXPECT_EQ(bus.at(Axp2101::kRegDcdcOn) & Axp2101::kDcdc3, 0);
    EXPECT_EQ(bus.at(Axp2101::kRegDcdcOn) & Axp2101::kDcdc1, Axp2101::kDcdc1);
}

TEST(Axp2101, BringUpLeavesSwitchedRailsOffEvenAfterAWarmReset) {
    MockBus bus;
    Axp2101 pmic(bus);
    // A previous image left every switched rail on, plus a rail this driver does not own.
    ASSERT_TRUE(bus.write8(Axp2101::kAddr, Axp2101::kRegDcdcOn, Axp2101::kDcdc1));
    ASSERT_TRUE(bus.write8(Axp2101::kAddr, Axp2101::kRegLdoOn, 0x40 | Axp2101::kSwitchedLdos));
    ASSERT_TRUE(pmic.bringUpRails());
    EXPECT_EQ(bus.at(Axp2101::kRegLdoOn), 0x40);
}

TEST(Axp2101, RailSwitchesPreserveTheHardwareState) {
    MockBus bus;
    Axp2101 pmic(bus);  // fresh driver object: no bringUpRails() first
    ASSERT_TRUE(bus.write8(Axp2101::kAddr, Axp2101::kRegDcdcOn, Axp2101::kDcdc1 | Axp2101::kDcdc4));
    ASSERT_TRUE(bus.write8(Axp2101::kAddr, Axp2101::kRegLdoOn, 0x40));
    ASSERT_TRUE(pmic.setDcdcOn(Axp2101::kDcdc5, true));
    EXPECT_EQ(bus.at(Axp2101::kRegDcdcOn), Axp2101::kDcdc1 | Axp2101::kDcdc4 | Axp2101::kDcdc5);
    ASSERT_TRUE(pmic.setLdoOn(Axp2101::kAldo1, true));
    EXPECT_EQ(bus.at(Axp2101::kRegLdoOn), 0x40 | Axp2101::kAldo1);
}

TEST(Axp2101, RefusesToTurnOffTheProcessorRail) {
    MockBus bus;
    Axp2101 pmic(bus);
    ASSERT_TRUE(bus.write8(Axp2101::kAddr, Axp2101::kRegDcdcOn, Axp2101::kDcdc1 | Axp2101::kDcdc4));
    EXPECT_FALSE(pmic.setDcdcOn(Axp2101::kDcdc1, false));
    EXPECT_FALSE(pmic.setDcdcOn(0xFF, false));
    EXPECT_EQ(bus.at(Axp2101::kRegDcdcOn), Axp2101::kDcdc1 | Axp2101::kDcdc4);
}

TEST(Axp2101, AFailedReadNeverWrites) {
    class DeadReadBus : public MockBus {
        bool read(uint8_t, uint8_t, uint8_t*, size_t) override { return false; }
    } bus;
    ASSERT_TRUE(bus.write8(Axp2101::kAddr, Axp2101::kRegDcdcOn, Axp2101::kDcdc1));
    Axp2101 pmic(bus);
    EXPECT_FALSE(pmic.setDcdcOn(Axp2101::kDcdc5, true));
    EXPECT_EQ(bus.at(Axp2101::kRegDcdcOn), Axp2101::kDcdc1);
}

TEST(Axp2101, FuelGaugeAndIrqClearRoundTrip) {
    MockBus bus;
    Axp2101 pmic(bus);
    uint8_t pct = 0;
    ASSERT_TRUE(bus.write8(Axp2101::kAddr, Axp2101::kRegBatteryPct, 42));
    ASSERT_TRUE(pmic.batteryPercent(pct));
    EXPECT_EQ(pct, 42);
    uint8_t status[3] = {};
    ASSERT_TRUE(bus.write(Axp2101::kAddr, Axp2101::kRegIrqStatus, std::vector<uint8_t>{0x01, 0x00, 0x80}.data(), 3));
    ASSERT_TRUE(pmic.readIrq(status));
    EXPECT_EQ(status[0], 0x01);
    EXPECT_EQ(status[2], 0x80);
    ASSERT_TRUE(pmic.clearIrq(status));
    EXPECT_EQ(bus.at(Axp2101::kRegIrqStatus), 0x01);
}

namespace {

// Records the order of writes, and fails writes to one register.
class OrderedBus : public MockBus {
public:
    int failReg = -1;
    std::vector<std::pair<uint8_t, uint8_t>> writes;
    bool write(uint8_t addr, uint8_t reg, const uint8_t* data, size_t len) override {
        if (reg == failReg) return false;
        writes.emplace_back(reg, data[0]);
        return MockBus::write(addr, reg, data, len);
    }
};

void everythingOn(OrderedBus& bus) {
    bus.write8(Axp2101::kAddr, Axp2101::kRegDcdcOn, 0x1F);
    bus.write8(Axp2101::kAddr, Axp2101::kRegLdoOn, Axp2101::kSwitchedLdos);
    bus.writes.clear();
}

}  // namespace

TEST(Axp2101, BringUpTurnsTheDisplayRailOffBeforeSettingItsVoltage) {
    OrderedBus bus;
    everythingOn(bus);
    ASSERT_TRUE(Axp2101(bus).bringUpRails());
    EXPECT_EQ(bus.at(Axp2101::kRegDcdcOn) & Axp2101::kDcdc5, 0);
    size_t off = bus.writes.size(), volts = bus.writes.size();
    for (size_t i = 0; i < bus.writes.size(); ++i) {
        if (bus.writes[i].first == Axp2101::kRegDcdcOn && !(bus.writes[i].second & Axp2101::kDcdc5) && off > i) off = i;
        if (bus.writes[i].first == Axp2101::kRegDcdc5V) volts = i;
    }
    ASSERT_LT(volts, bus.writes.size());
    EXPECT_LT(off, volts);
}

TEST(Axp2101, AVoltageWriteFailureStillLeavesEverySwitchedRailOff) {
    for (int reg : {int{Axp2101::kRegDcdc1V}, int{Axp2101::kRegDcdc4V}, int{Axp2101::kRegDcdc5V}}) {
        OrderedBus bus;
        everythingOn(bus);
        bus.failReg = reg;
        EXPECT_FALSE(Axp2101(bus).bringUpRails());
        EXPECT_EQ(bus.at(Axp2101::kRegLdoOn) & Axp2101::kSwitchedLdos, 0) << reg;
        EXPECT_EQ(bus.at(Axp2101::kRegDcdcOn) & Axp2101::kDcdc5, 0) << reg;
    }
}

TEST(Axp2101, AnLdoFailureDoesNotKeepTheDisplayRailOn) {
    OrderedBus bus;
    everythingOn(bus);
    bus.failReg = Axp2101::kRegLdoOn;
    EXPECT_FALSE(Axp2101(bus).bringUpRails());
    EXPECT_EQ(bus.at(Axp2101::kRegDcdcOn) & Axp2101::kDcdc5, 0);
}
