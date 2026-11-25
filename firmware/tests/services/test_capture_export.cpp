#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/capture/sim_capture_source.hpp"
#include "core/services/capture_service.hpp"
#include "core/services/security_service.hpp"
#include "fixtures/seeded_entropy.hpp"

// KEYSTONE (Armory II): armory.pcap.export is Tier-3 and runs ONLY through the Security-Vault
// crown-hold latch (security.request -> Local security.confirm -> Source::Confirmed re-dispatch).
// A real SecurityService and a real CaptureService share ONE bus.
namespace {
using namespace totem;
using armory::Band;
using ferrum::Command;
using ferrum::Source;
using ferrum::Tier;
using ferrum::Value;

struct Rig {
    ferrum::Bus bus;
    boards::SimBoard board;
    ServiceContext ctx{bus, board};
    fixtures::SeededEntropy entropy{1};
    SecurityService sec{entropy, fixtures::ownerPublic()};
    capture::SimCaptureSource src;
    CaptureService cap{src};
    std::vector<ferrum::Event> exported, challenge;
    uint32_t nonce = 1;

    Rig() {
        sec.start(ctx);
        cap.start(ctx);
        bus.subscribe("capture.exported", [this](const ferrum::Event& e) { exported.push_back(e); });
        bus.subscribe("security.challenge", [this](const ferrum::Event& e) { challenge.push_back(e); });
        // Capture one Wi-Fi frame so the active buffer has content.
        send("capture.start", Value(Value::Map{{"band", Value(int64_t{2})}, {"channel", Value(int64_t{6})}}));
        src.inject(capture::CapturedFrame{Band::Wifi24, 6, -50, 1000, std::vector<uint8_t>(24, 0xAB)});
        cap.tick(10);
    }

    ferrum::CommandResult send(const std::string& action, Value args, Source s = Source::Local,
                               Tier t = Tier::T1) {
        return bus.dispatch(Command{action, std::move(args), t, nonce++, s});
    }
    void wrist(bool present) { send("security.wrist", Value(Value::Map{{"present", Value(present)}})); }
    ferrum::CommandResult request() {
        return send("security.request", Value(Value::Map{{"action", Value(std::string("armory.pcap.export"))}}));
    }
    ferrum::CommandResult confirm(Source s = Source::Local) {
        const int64_t tok = challenge.back().data.get("token")->as<int64_t>();
        return send("security.confirm", Value(Value::Map{{"token", Value(tok)}}), s);
    }
};

}  // namespace

TEST(CaptureExport, DirectDispatchChallenges) {
    Rig r;
    r.wrist(true);
    EXPECT_EQ(r.send("armory.pcap.export", Value(Value::Map{}), Source::Local, Tier::T3).code, 202);
    EXPECT_EQ(r.send("armory.pcap.export", Value(Value::Map{}), Source::External, Tier::T3).code, 202);
    // Even a caller claiming a low tier cannot lower the registered T3.
    EXPECT_EQ(r.send("armory.pcap.export", Value(Value::Map{}), Source::Local, Tier::T0).code, 202);
    EXPECT_TRUE(r.exported.empty());
}

TEST(CaptureExport, ExportsOnlyViaLatch) {
    Rig r;
    r.wrist(true);
    ASSERT_EQ(r.request().code, 0);
    ASSERT_EQ(r.challenge.size(), 1u);
    EXPECT_TRUE(r.exported.empty());  // arming alone exports nothing
    EXPECT_EQ(r.confirm().code, 0);
    ASSERT_EQ(r.exported.size(), 1u);
    const Value& d = r.exported[0].data;
    EXPECT_EQ(d.get("linktype")->as<int64_t>(), 127);  // active band = Wifi24 (radiotap)
    const auto& pcap = d.get("pcap")->as<Value::Bytes>();
    EXPECT_GT(d.get("bytes")->as<int64_t>(), 0);
    EXPECT_EQ(static_cast<size_t>(d.get("bytes")->as<int64_t>()), pcap.size());
    ASSERT_GE(pcap.size(), 4u);
    EXPECT_EQ(pcap[0], 0xD4);
    EXPECT_EQ(pcap[1], 0xC3);
    EXPECT_EQ(pcap[2], 0xB2);
    EXPECT_EQ(pcap[3], 0xA1);
    // The latch is single-use: a second confirm of the same token exports nothing more.
    EXPECT_NE(r.confirm().code, 0);
    EXPECT_EQ(r.exported.size(), 1u);
}

TEST(CaptureExport, ExportsActiveBandBle) {
    Rig r;
    r.wrist(true);
    r.send("capture.start", Value(Value::Map{{"band", Value(int64_t{1})}, {"channel", Value(int64_t{37})}}));
    r.src.inject(capture::CapturedFrame{Band::Ble, 37, -60, 2000, std::vector<uint8_t>(20, 0xCD)});
    r.cap.tick(20);
    ASSERT_EQ(r.request().code, 0);
    EXPECT_EQ(r.confirm().code, 0);
    ASSERT_EQ(r.exported.size(), 1u);
    EXPECT_EQ(r.exported[0].data.get("linktype")->as<int64_t>(), 256);
}

TEST(CaptureExport, ExternalConfirmNoExport) {
    Rig r;
    r.wrist(true);
    ASSERT_EQ(r.request().code, 0);
    EXPECT_NE(r.confirm(Source::External).code, 0);
    EXPECT_TRUE(r.exported.empty());
}

TEST(CaptureExport, TimeoutNoExport) {
    Rig r;
    r.wrist(true);
    ASSERT_EQ(r.request().code, 0);
    r.sec.tick(r.board.clock().now_ms() + security::ConfirmationBroker::kWindowMs + 1);
    EXPECT_NE(r.confirm().code, 0);
    EXPECT_TRUE(r.exported.empty());
}

TEST(CaptureExport, LockedRequestNoExport) {
    Rig r;  // never on-wrist: trust is Locked, nothing can be armed
    EXPECT_NE(r.request().code, 0);
    EXPECT_TRUE(r.exported.empty());
}

TEST(CaptureExport, CapturedFrameNeverDispatches) {
    Rig r;
    // Frames are buffered only; ticking with frames present emits no export and dispatches nothing.
    for (int i = 0; i < 5; ++i)
        r.src.inject(capture::CapturedFrame{Band::Wifi24, 6, -50, 3000u + i, std::vector<uint8_t>(8, 0xEE)});
    r.cap.tick(30);
    EXPECT_TRUE(r.exported.empty());
    EXPECT_GE(r.cap.wifiBuffer().frameCount(), 6u);
}
