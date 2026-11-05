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

TEST(SimScanSource, RoundTripsWidenedBleAndWifiFields) {
    SimScanSource src;
    src.setActiveBands(static_cast<uint8_t>(kBle | kWifi));

    BleAdv adv;
    adv.addr = {0xAA, 0xBB, 0xCC, 0x00, 0x11, 0x22};
    adv.addrType = BleAddrType::RandomResolvable;
    adv.phy = BlePhy::LeCoded;
    adv.txPower = -4;
    adv.serviceData.push_back(ServiceData{0xFFFA, {0x0D, 0x01, 0x02}});  // ODID service data
    src.injectBle(adv, 100);

    WifiFrame wf;
    wf.type = WifiType::Action;
    wf.addr3 = {0x51, 0x6F, 0x9A, 0x01, 0x00, 0x00};
    wf.seq = 1234;
    wf.ies.push_back(InfoElement{0, {'n', 'e', 't'}});       // SSID IE
    wf.ies.push_back(InfoElement{221, {0xFA, 0x0B, 0xBC}});  // vendor-specific IE
    src.injectWifi(wf, 110);

    std::vector<Observation> out;
    src.poll(out);
    ASSERT_EQ(out.size(), 2u);

    const auto& gotBle = std::get<BleAdv>(out[0].data);
    EXPECT_EQ(gotBle.addrType, BleAddrType::RandomResolvable);
    EXPECT_EQ(gotBle.phy, BlePhy::LeCoded);
    ASSERT_TRUE(gotBle.txPower.has_value());
    EXPECT_EQ(*gotBle.txPower, -4);
    ASSERT_EQ(gotBle.serviceData.size(), 1u);
    EXPECT_EQ(gotBle.serviceData[0].uuid, 0xFFFA);
    EXPECT_EQ(gotBle.serviceData[0].bytes.size(), 3u);

    const auto& gotWf = std::get<WifiFrame>(out[1].data);
    EXPECT_EQ(gotWf.type, WifiType::Action);
    EXPECT_EQ(gotWf.seq, 1234u);
    EXPECT_EQ(gotWf.addr3[0], 0x51);
    ASSERT_EQ(gotWf.ies.size(), 2u);
    EXPECT_EQ(gotWf.ies[1].tagId, 221);
}
