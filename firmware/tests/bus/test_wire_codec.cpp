#include <gtest/gtest.h>

#include "core/bus/wire_codec.hpp"

using namespace ferrum;

namespace {

Value roundTrip(const Value& v) {
    std::vector<uint8_t> out;
    wire::encodeValue(out, v);
    auto back = wire::decodeValue(out);
    EXPECT_TRUE(back.has_value());
    return back.value_or(Value());
}

}  // namespace

TEST(WireCodec, RoundTripsEveryValueKind) {
    EXPECT_EQ(roundTrip(Value()), Value());                          // null
    EXPECT_EQ(roundTrip(Value(true)), Value(true));                  // bool
    EXPECT_EQ(roundTrip(Value(false)), Value(false));
    EXPECT_EQ(roundTrip(Value(int64_t{-123456789012345})), Value(int64_t{-123456789012345}));
    EXPECT_EQ(roundTrip(Value(int64_t{0x7FFFFFFFFFFFFFFF})), Value(int64_t{0x7FFFFFFFFFFFFFFF}));
    EXPECT_EQ(roundTrip(Value(3.141592653589793)), Value(3.141592653589793));
    EXPECT_EQ(roundTrip(Value(std::string("héllo \x01\x02"))), Value(std::string("héllo \x01\x02")));
    EXPECT_EQ(roundTrip(Value(Value::Bytes{0, 1, 2, 255, 128})), Value(Value::Bytes{0, 1, 2, 255, 128}));
}

TEST(WireCodec, RoundTripsNestedMapAndArray) {
    Value::Map m;
    m.emplace("submode", Value(int64_t{6}));
    m.emplace("name", Value(std::string("tracker")));
    m.emplace("flags", Value(Value::Array{Value(true), Value(int64_t{2}), Value(std::string("x"))}));
    m.emplace("raw", Value(Value::Bytes{0xDE, 0xAD}));
    Value v(std::move(m));
    EXPECT_EQ(roundTrip(v), v);
}

TEST(WireCodec, MapKeysEmitInSortedOrderDeterministically) {
    Value::Map m1;
    m1.emplace("b", Value(int64_t{2}));
    m1.emplace("a", Value(int64_t{1}));
    Value::Map m2;
    m2.emplace("a", Value(int64_t{1}));
    m2.emplace("b", Value(int64_t{2}));
    std::vector<uint8_t> e1, e2;
    wire::encodeValue(e1, Value(std::move(m1)));
    wire::encodeValue(e2, Value(std::move(m2)));
    EXPECT_EQ(e1, e2);  // std::map iteration order makes encoding insertion-order-independent
}

TEST(WireCodec, CommandRoundTrip) {
    Command c;
    c.action = "armory.enable";
    c.tier = Tier::T1;
    c.nonce = 0xABCDEF01;
    c.source = Source::Local;
    c.args = Value(Value::Map{{"submode", Value(int64_t{3})}});
    auto bytes = wire::encodeCommand(c);
    auto back = wire::decodeCommand(bytes);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->action, c.action);
    EXPECT_EQ(back->tier, c.tier);
    EXPECT_EQ(back->nonce, c.nonce);
    EXPECT_EQ(back->source, c.source);
    EXPECT_EQ(back->args, c.args);
}

TEST(WireCodec, EventRoundTrip) {
    Event e;
    e.topic = "capture.exported";
    e.data = Value(Value::Map{{"linktype", Value(int64_t{256})}, {"bytes", Value(int64_t{41})}});
    auto bytes = wire::encodeEvent(e);
    auto back = wire::decodeEvent(bytes);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->topic, e.topic);
    EXPECT_EQ(back->data, e.data);
}

TEST(WireCodec, RejectsMalformedWithoutThrowingOrOverreading) {
    EXPECT_FALSE(wire::decodeValue({}).has_value());               // empty
    EXPECT_FALSE(wire::decodeValue({0x09}).has_value());           // unknown tag
    EXPECT_FALSE(wire::decodeValue({0x02, 0x00, 0x00}).has_value());  // int64 truncated
    EXPECT_FALSE(wire::decodeValue({0x04, 0xFF, 0xFF, 0xFF, 0xFF}).has_value());  // string len >> buffer
    EXPECT_FALSE(wire::decodeValue({0x06, 0x01, 0x00, 0x00, 0x00}).has_value());  // map claims 1 entry, none present
    // Trailing garbage after a valid value is rejected (whole-buffer decode).
    std::vector<uint8_t> v;
    wire::encodeValue(v, Value(int64_t{1}));
    v.push_back(0x00);
    EXPECT_FALSE(wire::decodeValue(v).has_value());
}

TEST(WireCodec, RejectsTooDeeplyNested) {
    // Build kMaxDepth+2 nested single-element arrays: deeper than the limit -> rejected.
    std::vector<uint8_t> deep;
    const int depth = wire::kMaxDepth + 2;
    for (int i = 0; i < depth; ++i) {
        deep.push_back(0x07);              // array tag
        deep.push_back(0x01);              // count = 1 (u32 LE)
        deep.push_back(0x00);
        deep.push_back(0x00);
        deep.push_back(0x00);
    }
    deep.push_back(0x00);  // innermost null
    EXPECT_FALSE(wire::decodeValue(deep).has_value());
}

TEST(WireCodec, RejectsHugeLengthWithoutOverflow) {
    // A bytes value claiming 0xFFFFFFFF bytes in a 5-byte buffer. The bounds check must reject it;
    // on a 32-bit size_t target (ESP32) the old `i + len > n` wrapped and passed -> OOB read.
    EXPECT_FALSE(wire::decodeValue({0x05, 0xFF, 0xFF, 0xFF, 0xFF}).has_value());
    EXPECT_FALSE(wire::decodeValue({0x04, 0xFF, 0xFF, 0xFF, 0xFF}).has_value());  // string
}

TEST(WireCodec, RejectsNonCanonicalMapKeys) {
    // map, count 2, key "a" twice -> not strictly increasing -> rejected (would be first-wins in C++
    // but last-wins in JS, so both stacks must reject it).
    std::vector<uint8_t> dup = {0x06, 0x02, 0x00, 0x00, 0x00,
                                0x01, 0x00, 0x00, 0x00, 'a', 0x02, 1, 0, 0, 0, 0, 0, 0, 0,
                                0x01, 0x00, 0x00, 0x00, 'a', 0x02, 2, 0, 0, 0, 0, 0, 0, 0};
    EXPECT_FALSE(wire::decodeValue(dup).has_value());
    // keys "b" then "a": out of order -> rejected.
    std::vector<uint8_t> unordered = {0x06, 0x02, 0x00, 0x00, 0x00,
                                      0x01, 0x00, 0x00, 0x00, 'b', 0x00,
                                      0x01, 0x00, 0x00, 0x00, 'a', 0x00};
    EXPECT_FALSE(wire::decodeValue(unordered).has_value());
    // sorted, unique -> accepted.
    std::vector<uint8_t> ok = {0x06, 0x02, 0x00, 0x00, 0x00,
                               0x01, 0x00, 0x00, 0x00, 'a', 0x00,
                               0x01, 0x00, 0x00, 0x00, 'b', 0x00};
    EXPECT_TRUE(wire::decodeValue(ok).has_value());
}

TEST(WireCodec, RejectsInvalidUtf8String) {
    // string, len 2, bytes 0xFF 0xFE -> not valid UTF-8 -> rejected (JS TextDecoder is strict too).
    EXPECT_FALSE(wire::decodeValue({0x04, 0x02, 0x00, 0x00, 0x00, 0xFF, 0xFE}).has_value());
    // a valid 2-byte UTF-8 sequence (U+00E9 = C3 A9) is accepted.
    EXPECT_TRUE(wire::decodeValue({0x04, 0x02, 0x00, 0x00, 0x00, 0xC3, 0xA9}).has_value());
}

TEST(WireCodec, DecodeCommandRejectsBadTierAndSource) {
    Command c;
    c.action = "x";
    c.tier = Tier::T1;
    c.source = Source::Local;
    c.args = Value();
    auto bytes = wire::encodeCommand(c);
    // tier byte is right after the 4-byte action length + 1-byte action "x".
    auto badTier = bytes;
    badTier[5] = 9;  // > T3
    EXPECT_FALSE(wire::decodeCommand(badTier).has_value());
    auto badSource = bytes;
    badSource[5 + 1 + 4] = 9;  // source byte after tier(1)+nonce(4); > Confirmed
    EXPECT_FALSE(wire::decodeCommand(badSource).has_value());
}
