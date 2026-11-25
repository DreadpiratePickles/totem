#include <gtest/gtest.h>

#include <vector>

#include "boards/sim/sim_board.hpp"
#include "core/bus/bus.hpp"
#include "core/capture/sim_capture_source.hpp"
#include "core/services/capture_service.hpp"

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
    capture::SimCaptureSource src;
    CaptureService svc{src};
    std::vector<ferrum::Event> states;
    uint32_t nonce = 1;

    Rig() {
        svc.start(ctx);
        bus.subscribe("capture.state", [this](const ferrum::Event& e) { states.push_back(e); });
    }

    ferrum::CommandResult cmd(const char* action, Value args) {
        return bus.dispatch(Command{action, std::move(args), Tier::T1, nonce++, Source::Local});
    }
    ferrum::CommandResult start(int64_t band, int64_t ch) {
        return cmd("capture.start", Value(Value::Map{{"band", Value(band)}, {"channel", Value(ch)}}));
    }
    void inject(Band b, uint8_t ch, uint64_t t, size_t n = 24) {
        src.inject(capture::CapturedFrame{b, ch, -50, t, std::vector<uint8_t>(n, 0xAB)});
    }
};

int64_t intOf(const Value& m, const char* k) { return m.get(k)->as<int64_t>(); }

}  // namespace

TEST(CaptureService, Name) {
    Rig r;
    EXPECT_STREQ(r.svc.name(), "capture");
    EXPECT_FALSE(r.svc.capturing());
}

TEST(CaptureService, StartCapturesMatchingBand) {
    Rig r;
    EXPECT_EQ(r.start(2, 6).code, 0);
    r.inject(Band::Wifi24, 6, 1000);
    r.inject(Band::Ble, 37, 2000);
    r.states.clear();
    r.svc.tick(10);
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 1u);
    EXPECT_EQ(r.svc.bleBuffer().frameCount(), 0u);
    ASSERT_EQ(r.states.size(), 1u);
    const Value& s = r.states.back().data;
    EXPECT_TRUE(s.get("capturing")->as<bool>());
    EXPECT_EQ(intOf(s, "band"), 2);
    EXPECT_EQ(intOf(s, "channel"), 6);
    EXPECT_EQ(intOf(s, "frames"), 1);
    EXPECT_EQ(intOf(s, "bytes"), 15 + 24);  // radiotap header + frame
}

TEST(CaptureService, BleBandRoutesToBleBuffer) {
    Rig r;
    EXPECT_EQ(r.start(1, 37).code, 0);
    r.inject(Band::Wifi24, 6, 1000);
    r.inject(Band::Ble, 37, 2000);
    r.svc.tick(10);
    EXPECT_EQ(r.svc.bleBuffer().frameCount(), 1u);
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 0u);
    EXPECT_EQ(r.svc.activeBand(), Band::Ble);
    EXPECT_EQ(&r.svc.activeBuffer(), &r.svc.bleBuffer());
    EXPECT_EQ(intOf(r.states.back().data, "bytes"), 10 + 4 + 24 + 3);  // PHDR + AA + frame + CRC
}

TEST(CaptureService, NotCapturingBeforeStart) {
    Rig r;
    r.inject(Band::Wifi24, 6, 1000);
    r.svc.tick(10);
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 0u);
}

TEST(CaptureService, StopHalts) {
    Rig r;
    r.start(2, 6);
    r.inject(Band::Wifi24, 6, 1000);
    r.svc.tick(10);
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 1u);
    EXPECT_EQ(r.cmd("capture.stop", Value(Value::Map{})).code, 0);
    EXPECT_FALSE(r.states.back().data.get("capturing")->as<bool>());
    r.inject(Band::Wifi24, 6, 2000);
    r.svc.tick(20);
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 1u);  // buffers kept, nothing new
    EXPECT_EQ(intOf(r.states.back().data, "frames"), 1);
}

TEST(CaptureService, ClearEmpties) {
    Rig r;
    r.start(2, 6);
    r.inject(Band::Wifi24, 6, 1000);
    r.svc.tick(10);
    EXPECT_EQ(r.cmd("capture.clear", Value(Value::Map{})).code, 0);
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 0u);
    EXPECT_EQ(r.svc.bleBuffer().frameCount(), 0u);
    EXPECT_EQ(intOf(r.states.back().data, "frames"), 0);
    EXPECT_EQ(intOf(r.states.back().data, "bytes"), 0);
}

TEST(CaptureService, ClearEmptiesBothBuffers) {
    Rig r;
    r.start(2, 6);
    r.inject(Band::Wifi24, 6, 1000);
    r.svc.tick(10);
    r.start(1, 37);
    r.inject(Band::Ble, 37, 2000);
    r.svc.tick(20);
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 1u);
    EXPECT_EQ(r.svc.bleBuffer().frameCount(), 1u);
    r.cmd("capture.clear", Value(Value::Map{}));
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 0u);
    EXPECT_EQ(r.svc.bleBuffer().frameCount(), 0u);
}

TEST(CaptureService, BadArgsRejected) {
    Rig r;
    r.inject(Band::Wifi24, 6, 1000);
    EXPECT_EQ(r.cmd("capture.start", Value(int64_t{5})).code, 400);  // non-map
    EXPECT_EQ(r.cmd("capture.start", Value(Value::Map{{"channel", Value(int64_t{6})}})).code, 400);  // no band
    EXPECT_EQ(r.cmd("capture.start", Value(Value::Map{{"band", Value(int64_t{2})}})).code, 400);     // no channel
    EXPECT_EQ(r.start(3, 6).code, 400);  // unknown band
    EXPECT_EQ(r.start(0, 6).code, 400);
    EXPECT_EQ(r.start(2, 256).code, 400);  // channel out of range
    EXPECT_EQ(r.start(2, -1).code, 400);
    EXPECT_EQ(r.cmd("capture.start", Value(Value::Map{{"band", Value("2")}, {"channel", Value(int64_t{6})}})).code,
              400);  // wrong type
    EXPECT_EQ(r.cmd("capture.hop", Value(Value::Map{})).code, 400);
    EXPECT_EQ(r.cmd("capture.hop", Value(Value::Map{{"on", Value(int64_t{1})}})).code, 400);
    EXPECT_FALSE(r.svc.capturing());
    r.svc.tick(10);
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 0u);
}

TEST(CaptureService, HopRecordsFlagAndEmitsState) {
    Rig r;
    EXPECT_FALSE(r.svc.hopping());
    r.states.clear();
    EXPECT_EQ(r.cmd("capture.hop", Value(Value::Map{{"on", Value(true)}})).code, 0);
    EXPECT_TRUE(r.svc.hopping());
    EXPECT_EQ(r.states.size(), 1u);
    r.cmd("capture.hop", Value(Value::Map{{"on", Value(false)}}));
    EXPECT_FALSE(r.svc.hopping());
}

TEST(CaptureService, StateOnlyEmittedOnChange) {
    Rig r;
    r.start(2, 6);
    r.states.clear();
    r.svc.tick(10);  // nothing new since start published
    r.svc.tick(20);
    EXPECT_TRUE(r.states.empty());
    r.inject(Band::Wifi24, 6, 1000);
    r.svc.tick(30);
    EXPECT_EQ(r.states.size(), 1u);
    r.svc.tick(40);
    EXPECT_EQ(r.states.size(), 1u);
}

TEST(CaptureService, FrameNeverTriggersOtherTopics) {
    // A captured frame only buffers + publishes capture.state; nothing else is emitted.
    Rig r;
    int other = 0;
    r.bus.subscribe("armory.detection", [&](const ferrum::Event&) { ++other; });
    r.start(2, 6);
    r.inject(Band::Wifi24, 6, 1000);
    r.svc.tick(10);
    EXPECT_EQ(other, 0);
}

TEST(CaptureService, AnExternalCallerCannotClearTheCapture) {
    Rig r;
    r.start(2, 6);
    r.inject(Band::Wifi24, 6, 1000);
    r.svc.tick(10);
    const auto res = r.bus.dispatch({"capture.clear", Value(Value::Map{}), ferrum::Tier::T1, 1, ferrum::Source::External});
    EXPECT_EQ(res.code, 403);
    EXPECT_EQ(r.svc.wifiBuffer().frameCount(), 1u);
}
