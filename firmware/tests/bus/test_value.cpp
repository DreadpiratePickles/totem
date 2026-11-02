#include <gtest/gtest.h>

#include "core/bus/value.hpp"

TEST(Value, HoldsAndComparesScalarsAndMaps) {
    ferrum::Value v = int64_t{42};
    EXPECT_TRUE(v.is<int64_t>());
    EXPECT_EQ(v.as<int64_t>(), 42);
    ferrum::Value m = ferrum::Value::Map{{"hr", int64_t{72}}};
    EXPECT_EQ(m.get("hr")->as<int64_t>(), 72);
    EXPECT_EQ(m.get("missing"), nullptr);
    EXPECT_EQ(m, (ferrum::Value::Map{{"hr", int64_t{72}}}));
}

// Additional coverage beyond the brief's required test.
TEST(Value, AsThrowsBadVariantAccessOnMismatch) {
    ferrum::Value v = int64_t{1};
    EXPECT_THROW(v.as<std::string>(), std::bad_variant_access);
    EXPECT_THROW(v.as<ferrum::Value::Map>(), std::bad_variant_access);
}

TEST(Value, GetOnNonMapReturnsNullptrWithoutThrowing) {
    ferrum::Value v = int64_t{1};
    EXPECT_EQ(v.get("x"), nullptr);
    ferrum::Value n;
    EXPECT_TRUE(n.is<std::monostate>());
    EXPECT_EQ(n.get("x"), nullptr);
}

TEST(Value, ConstructsFromEveryAlternativeAndCompares) {
    EXPECT_TRUE(ferrum::Value(true).is<bool>());
    EXPECT_TRUE(ferrum::Value(1.5).is<double>());
    EXPECT_TRUE(ferrum::Value("hi").is<std::string>());  // not bool
    EXPECT_TRUE(ferrum::Value(7).is<int64_t>());          // plain int -> int64_t
    EXPECT_TRUE(ferrum::Value(ferrum::Value::Bytes{1, 2}).is<ferrum::Value::Bytes>());
    EXPECT_EQ(ferrum::Value("a"), ferrum::Value(std::string("a")));
    EXPECT_NE(ferrum::Value(int64_t{1}), ferrum::Value(1.0));
    EXPECT_NE(ferrum::Value(int64_t{1}), ferrum::Value(int64_t{2}));
}

TEST(Value, NestedMapsAndArraysCompareByValue) {
    ferrum::Value a = ferrum::Value::Map{
        {"vitals", ferrum::Value::Map{{"hr", int64_t{72}}}},
        {"tags", ferrum::Value::Array{"a", int64_t{2}, ferrum::Value{}}}};
    ferrum::Value b = a;
    EXPECT_EQ(a, b);
    ASSERT_NE(a.get("vitals"), nullptr);
    EXPECT_EQ(a.get("vitals")->get("hr")->as<int64_t>(), 72);
    EXPECT_EQ(a.get("tags")->as<ferrum::Value::Array>().size(), 3u);
    b.as<ferrum::Value::Map>()["vitals"] = int64_t{0};
    EXPECT_NE(a, b);
}
