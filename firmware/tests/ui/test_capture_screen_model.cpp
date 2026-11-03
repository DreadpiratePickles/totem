// Model-binding test for totem::ui::CaptureScreenModel. onEvent folds capture.state /
// capture.exported -- the EXACT ferrum::Value::Map shapes CaptureService emits (see
// core/services/capture_service.hpp) -- into one CaptureView. No LVGL / no display: keeps
// totem_tests LVGL-free.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "core/bus/bus.hpp"
#include "core/ui/capture_screen_model.hpp"

namespace {

using totem::ui::CaptureScreenModel;
using ferrum::Value;

Value i64(int64_t v) { return Value(v); }

// Payloads are byte-for-byte the Maps CaptureService emits.
ferrum::Event stateEvent(bool capturing, int band, int channel, int frames, int bytes) {
    return ferrum::Event{"capture.state", Value(Value::Map{{"capturing", Value(capturing)},
                                                           {"band", i64(band)},
                                                           {"channel", i64(channel)},
                                                           {"frames", i64(frames)},
                                                           {"bytes", i64(bytes)}})};
}
ferrum::Event exportedEvent(int linktype, int bytes, std::vector<uint8_t> pcap) {
    return ferrum::Event{"capture.exported", Value(Value::Map{{"linktype", i64(linktype)},
                                                              {"bytes", i64(bytes)},
                                                              {"pcap", Value(std::move(pcap))}})};
}

TEST(CaptureScreenModel, BuildsViewFromBusEvents) {
    ferrum::Bus bus;
    CaptureScreenModel m;
    for (const char* t : {"capture.state", "capture.exported"})
        bus.subscribe(t, [&](const ferrum::Event& e) { m.onEvent(e); });

    EXPECT_FALSE(m.view().capturing);
    EXPECT_FALSE(m.view().exported);

    bus.publish(stateEvent(true, 2, 6, 3, 900));
    bus.publish(exportedEvent(127, 1024, std::vector<uint8_t>{0xD4, 0xC3, 0xB2, 0xA1}));

    const auto& v = m.view();
    EXPECT_TRUE(v.capturing);
    EXPECT_EQ(v.band, 2);
    EXPECT_EQ(v.channel, 6);
    EXPECT_EQ(v.frames, 3);
    EXPECT_EQ(v.bytes, 900);
    EXPECT_TRUE(v.exported);
    EXPECT_EQ(v.lastPcapBytes, 1024);
}

TEST(CaptureScreenModel, IgnoresMalformedEvents) {
    CaptureScreenModel m;
    m.onEvent(stateEvent(true, 2, 6, 3, 900));

    m.onEvent(ferrum::Event{"capture.state", Value(int64_t{5})});  // non-map
    m.onEvent(ferrum::Event{"capture.state",
                            Value(Value::Map{{"capturing", Value(false)}})});  // missing keys
    m.onEvent(ferrum::Event{"capture.state", Value(Value::Map{{"capturing", i64(0)},
                                                              {"band", i64(1)},
                                                              {"channel", i64(1)},
                                                              {"frames", i64(1)},
                                                              {"bytes", i64(1)}})});  // bad type
    m.onEvent(stateEvent(false, 1, 37, -1, 5));  // negative
    m.onEvent(ferrum::Event{"capture.exported",
                            Value(Value::Map{{"bytes", Value(std::string("x"))}})});
    m.onEvent(ferrum::Event{"capture.other", Value(Value::Map{})});

    EXPECT_TRUE(m.view().capturing);
    EXPECT_EQ(m.view().frames, 3);
    EXPECT_EQ(m.view().bytes, 900);
    EXPECT_FALSE(m.view().exported);
}

}  // namespace
