#include <gtest/gtest.h>

#include "core/armory/detection_table.hpp"

using namespace totem::armory;

namespace {
Mac macOf(uint32_t i) {
    return Mac{0x02, 0x00, static_cast<uint8_t>(i >> 16), static_cast<uint8_t>(i >> 8),
               static_cast<uint8_t>(i), 0x01};
}
}  // namespace

TEST(DetectionTable, EvictsOldestLastSeenWhenNewAddrExceedsCap) {
    DetectionTable t(Submode::BleSurvey);
    const size_t cap = DetectionTable::kMaxRows;
    // addr i seen at time 1000 + i, so addr 0 is the oldest.
    for (uint32_t i = 0; i < cap; ++i) t.upsert(Band::Ble, macOf(i), -60, 1000 + i, "x");
    ASSERT_EQ(t.size(), cap);

    t.upsert(Band::Ble, macOf(static_cast<uint32_t>(cap)), -60, 5000, "new");
    EXPECT_EQ(t.size(), cap);
    EXPECT_EQ(t.find(macOf(0)), nullptr);  // oldest evicted
    EXPECT_NE(t.find(macOf(1)), nullptr);
    EXPECT_NE(t.find(macOf(static_cast<uint32_t>(cap))), nullptr);
}

TEST(DetectionTable, EvictionFollowsLastSeenNotInsertionOrder) {
    DetectionTable t(Submode::BleSurvey);
    const size_t cap = DetectionTable::kMaxRows;
    for (uint32_t i = 0; i < cap; ++i) t.upsert(Band::Ble, macOf(i), -60, 1000 + i, "x");
    // Refresh addr 0 so addr 1 becomes the oldest.
    t.upsert(Band::Ble, macOf(0), -60, 9000, "x");
    t.upsert(Band::Ble, macOf(static_cast<uint32_t>(cap)), -60, 9100, "new");
    EXPECT_NE(t.find(macOf(0)), nullptr);
    EXPECT_EQ(t.find(macOf(1)), nullptr);
    EXPECT_EQ(t.size(), cap);
}

TEST(DetectionTable, ExistingAddrUpsertAtCapDoesNotEvict) {
    DetectionTable t(Submode::BleSurvey);
    const size_t cap = DetectionTable::kMaxRows;
    for (uint32_t i = 0; i < cap; ++i) t.upsert(Band::Ble, macOf(i), -60, 1000 + i, "x");
    const Detection& d = t.upsert(Band::Ble, macOf(5), -40, 7000, "x");
    EXPECT_EQ(d.hits, 2u);
    EXPECT_EQ(t.size(), cap);
    EXPECT_NE(t.find(macOf(0)), nullptr);  // oldest still present
}

TEST(DetectionTable, ExpireDropsStaleKeepsFresh) {
    DetectionTable t(Submode::BleSurvey);
    t.upsert(Band::Ble, macOf(1), -60, 1000, "old");
    t.upsert(Band::Ble, macOf(2), -60, 9000, "fresh");
    EXPECT_EQ(t.expire(10000, 5000), 1u);  // old is 9000ms stale, fresh 1000ms
    EXPECT_EQ(t.find(macOf(1)), nullptr);
    EXPECT_NE(t.find(macOf(2)), nullptr);
    EXPECT_EQ(t.size(), 1u);
}
