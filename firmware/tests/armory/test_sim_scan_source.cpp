#include <gtest/gtest.h>

#include "core/armory/sim_scan_source.hpp"

using namespace totem::armory;

namespace {
constexpr uint8_t kBle = static_cast<uint8_t>(Band::Ble);
constexpr uint8_t kWifi = static_cast<uint8_t>(Band::Wifi24);
}  // namespace

TEST(SimScanSource, DeliversOnlyActiveBandObservations) {
    SimScanSource src;
    src.setActiveBands(kBle);

    BleAdv adv;
    adv.name = "tag";
    adv.rssi = -50;
    WifiFrame wf;
    wf.channel = 6;
    wf.rssi = -60;
    src.injectBle(adv, 100);
    src.injectWifi(wf, 110);

    std::vector<Observation> out;
    src.poll(out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].band, Band::Ble);
    EXPECT_EQ(out[0].t_ms, 100u);
    ASSERT_TRUE(std::holds_alternative<BleAdv>(out[0].data));
    EXPECT_EQ(std::get<BleAdv>(out[0].data).name, "tag");

    // The Wi-Fi frame stays queued; widen the mask and add one of each.
    src.setActiveBands(static_cast<uint8_t>(kBle | kWifi));
    src.injectBle(adv, 200);
    src.injectWifi(wf, 210);

    out.clear();
    src.poll(out);
    ASSERT_EQ(out.size(), 3u);
    int ble = 0, wifi = 0;
    bool sawQueuedWifi = false;
    for (const auto& o : out) {
        if (o.band == Band::Ble) ++ble;
        if (o.band == Band::Wifi24) {
            ++wifi;
            if (o.t_ms == 110) sawQueuedWifi = true;
        }
    }
    EXPECT_EQ(ble, 1);
    EXPECT_EQ(wifi, 2);
    EXPECT_TRUE(sawQueuedWifi);

    // poll drains what it delivered.
    out.clear();
    src.poll(out);
    EXPECT_TRUE(out.empty());
}
