#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "core/armory/co_travel.hpp"
#include "core/armory/submodes/trackerwatch_submode.hpp"
#include "core/hal/sim_motion_hub.hpp"

using namespace totem::armory;
using totem::hal::MotionEvent;
using totem::hal::MotionKind;

namespace {

constexpr Mac kTag{0xD1, 0x22, 0x33, 0x44, 0x55, 0x66};
constexpr uint64_t kMin = 60000;

Mac macOf(uint32_t i) {
    return {0xC0, 0x01, static_cast<uint8_t>(i >> 24), static_cast<uint8_t>(i >> 16), static_cast<uint8_t>(i >> 8),
            static_cast<uint8_t>(i)};
}

struct Walker {
    CoTravel c;
    uint64_t t = 1000;

    void motion(MotionKind k, uint32_t count = 0) { c.onMotion(MotionEvent{k, t, count, 0}); }
    // Walk `metres` in 10 m steps of 7 s. The tag is heard at each step while `heard(metres so far)`.
    template <typename F>
    void walk(int metres, F heard) {
        motion(MotionKind::ActivityWalk);
        for (int m = 10; m <= metres; m += 10) {
            t += 7000;
            motion(MotionKind::Pdr, 1000);
            if (heard(m)) c.onSighting(kTag, t);
        }
        motion(MotionKind::ActivityStill);
    }
    void walkWithTag(int metres) {
        walk(metres, [](int) { return true; });
    }
    void drive(uint64_t ms, uint64_t everyMs) {
        motion(MotionKind::ActivityVehicle);
        for (uint64_t d = 0; d <= ms; d += everyMs) {
            c.onSighting(kTag, t);
            t += everyMs;
        }
        motion(MotionKind::ActivityStill);
    }
    // Sit still hearing the tag once a minute.
    void sitWithTag(uint64_t minutes) {
        motion(MotionKind::ActivityStill);
        for (uint64_t i = 0; i < minutes; ++i) {
            t += kMin;
            c.onSighting(kTag, t);
        }
    }
    bool hit() const { return c.escalated(kTag); }
};

}  // namespace

// ---- both conditions are needed ----

TEST(CoTravel, TimeAloneNeverEscalates) {
    Walker w;
    w.sitWithTag(23 * 60);  // 23 hours next to it, never moving
    EXPECT_FALSE(w.hit());
}

TEST(CoTravel, MovementAloneNeverEscalates) {
    Walker w;
    w.walkWithTag(2000);  // 2 km together in about 23 minutes
    EXPECT_FALSE(w.hit());
}

TEST(CoTravel, TimeAndWalkingTogetherEscalates) {
    Walker w;
    w.sitWithTag(20);
    EXPECT_FALSE(w.hit());
    w.walkWithTag(500);
    EXPECT_FALSE(w.hit());  // far enough, but only about 26 minutes
    w.sitWithTag(10);
    EXPECT_TRUE(w.hit());
}

TEST(CoTravel, TimeAndVehicleTogetherEscalates) {
    Walker w;
    w.drive(6 * kMin, 10000);
    EXPECT_FALSE(w.hit());
    w.sitWithTag(30);
    EXPECT_TRUE(w.hit());
}

TEST(CoTravel, ShortRideIsNotEnoughButRidesAddUp) {
    Walker w;
    w.drive(2 * kMin, 10000);
    w.sitWithTag(40);
    EXPECT_FALSE(w.hit());
    w.drive(2 * kMin, 10000);
    EXPECT_FALSE(w.hit());
    w.drive(2 * kMin, 10000);
    EXPECT_TRUE(w.hit());
}

TEST(CoTravel, ThresholdsAreInclusive) {
    // Exactly 400 m together and exactly 30 minutes, third sighting.
    CoTravel c;
    c.onSighting(kTag, 0);
    for (int i = 0; i < 40; ++i) {
        c.onMotion({MotionKind::Pdr, 0, 1000, 0});
        c.onSighting(kTag, 1);
    }
    EXPECT_FALSE(c.escalated(kTag));
    EXPECT_FALSE(c.onSighting(kTag, CoTravel::kMinSpanMs - 1));
    EXPECT_TRUE(c.onSighting(kTag, CoTravel::kMinSpanMs));

    CoTravel shortBy10m;
    shortBy10m.onSighting(kTag, 0);
    for (int i = 0; i < 39; ++i) {
        shortBy10m.onMotion({MotionKind::Pdr, 0, 1000, 0});
        shortBy10m.onSighting(kTag, 1);
    }
    EXPECT_FALSE(shortBy10m.onSighting(kTag, CoTravel::kMinSpanMs));
}

// ---- a stationary tag must not look like a follower ----

TEST(CoTravel, HomeTagHeardOnlyNearHomeOnLongWalks) {
    Walker w;
    for (int trip = 0; trip < 10; ++trip) {  // ten 1 km loops, tag heard within 30 m of the door
        w.sitWithTag(30);
        w.walk(1000, [](int m) { return m <= 30 || m >= 970; });
    }
    EXPECT_FALSE(w.hit());
}

TEST(CoTravel, HomeTagOnShortOutAndBackTrips) {
    Walker w;
    for (int trip = 0; trip < 20; ++trip) {
        w.sitWithTag(20);
        w.walk(200, [](int m) { return m <= 30 || m >= 170; });  // 140 m out of range
    }
    EXPECT_FALSE(w.hit());
}

TEST(CoTravel, PacingIndoorsInShortBoutsDoesNotAddUp) {
    Walker w;
    for (int i = 0; i < 100; ++i) {  // 100 indoor bouts of 20 m, always in range of the tag
        w.sitWithTag(10);
        w.walkWithTag(20);
    }
    EXPECT_FALSE(w.hit());
}

TEST(CoTravel, VehicleDeparturesAndArrivalsDoNotAddUp) {
    Walker w;
    for (int trip = 0; trip < 8; ++trip) {
        w.sitWithTag(30);
        w.motion(MotionKind::ActivityVehicle);
        w.c.onSighting(kTag, w.t += 5000);
        w.c.onSighting(kTag, w.t += 5000);
        w.t += 40 * kMin;  // the drive, out of range
        w.c.onSighting(kTag, w.t);
        w.c.onSighting(kTag, w.t += 5000);
        w.motion(MotionKind::ActivityStill);
    }
    EXPECT_FALSE(w.hit());
}

TEST(CoTravel, OtherMotionEventsAreNotMovement) {
    Walker w;
    for (int i = 0; i < 60; ++i) {
        for (MotionKind k : {MotionKind::Step, MotionKind::WristRaise, MotionKind::Glance, MotionKind::Pickup,
                             MotionKind::SignificantMotion, MotionKind::Rep, MotionKind::SwimLap,
                             MotionKind::FallCandidate, MotionKind::ActivityWalk, MotionKind::ActivityRun})
            w.motion(k, 100000);
        w.t += kMin;
        w.c.onSighting(kTag, w.t);
    }
    EXPECT_FALSE(w.hit());
}

TEST(CoTravel, OneHugeDeadReckoningJumpIsNotContiguous) {
    CoTravel c;
    c.onSighting(kTag, 0);
    c.onSighting(kTag, kMin);
    c.onMotion({MotionKind::Pdr, 0, 0xFFFFFFFFu, 0});
    EXPECT_FALSE(c.onSighting(kTag, 2 * CoTravel::kMinSpanMs));
}

// ---- the 24-hour window ----

TEST(CoTravel, EvidenceOlderThanTheWindowIsDropped) {
    Walker w;
    w.walkWithTag(500);  // movement now
    w.t += CoTravel::kWindowMs;
    w.sitWithTag(40);  // time, but a day later
    EXPECT_FALSE(w.hit());
    w.walkWithTag(500);  // fresh movement in the new window
    EXPECT_TRUE(w.hit());
}

TEST(CoTravel, EscalationEndsWithTheWindow) {
    Walker w;
    w.walkWithTag(500);
    w.sitWithTag(40);
    ASSERT_TRUE(w.hit());
    w.t += CoTravel::kWindowMs;
    EXPECT_FALSE(w.c.onSighting(kTag, w.t));
    EXPECT_FALSE(w.hit());
}

TEST(CoTravel, ExpireDropsOldRecords) {
    CoTravel c;
    c.onSighting(kTag, 1000);
    c.expire(1000 + CoTravel::kWindowMs);
    EXPECT_EQ(c.size(), 1u);
    c.expire(1000 + CoTravel::kWindowMs + 1);
    EXPECT_EQ(c.size(), 0u);
}

TEST(CoTravel, ClockGoingBackwardsDoesNotUnderflow) {
    CoTravel c;
    c.onSighting(kTag, 1000000);
    c.onSighting(kTag, 10);
    EXPECT_FALSE(c.onSighting(kTag, 5));
    c.expire(0);
    EXPECT_EQ(c.size(), 1u);
}

// ---- bounded memory against a flood of fake trackers ----

TEST(CoTravel, MemoryIsBounded) {
    CoTravel c;
    for (uint32_t i = 0; i < 5000; ++i) c.onSighting(macOf(i), i);
    EXPECT_EQ(c.size(), CoTravel::kMaxTracked);
    EXPECT_LE(sizeof(CoTravel), 40u * 1024);
}

TEST(CoTravel, FloodDoesNotEvictATrackerWithEvidence) {
    Walker w;
    w.walkWithTag(500);
    for (uint32_t i = 0; i < 1000; ++i)
        for (int k = 0; k < 5; ++k) w.c.onSighting(macOf(i), w.t + i);  // newer and seen often, but never moved
    w.sitWithTag(40);
    EXPECT_TRUE(w.hit());
}

TEST(CoTravel, FloodDoesNotEvictAnEscalatedTracker) {
    Walker w;
    w.walkWithTag(500);
    w.sitWithTag(40);
    ASSERT_TRUE(w.hit());
    for (uint32_t i = 0; i < 1000; ++i) w.c.onSighting(macOf(i), w.t + i);
    EXPECT_TRUE(w.hit());
}

TEST(CoTravel, TrackersAreIndependent) {
    Walker w;
    const Mac other = macOf(7);
    w.c.onSighting(other, w.t);
    w.walkWithTag(500);
    w.sitWithTag(40);
    EXPECT_TRUE(w.hit());
    w.c.onSighting(other, w.t);
    w.c.onSighting(other, w.t + 1);
    EXPECT_FALSE(w.c.escalated(other));
}

// ---- TrackerWatch wiring ----

namespace {
struct LastSink : DetectSink {
    std::vector<Detection> all;
    void onDetection(const Detection& d) override { all.push_back(d); }
    void onProximity(const Proximity&) override {}
};
Observation dult(uint8_t flags, uint64_t t) {
    BleAdv a;
    a.addr = kTag;
    a.serviceData.push_back(ServiceData{0xFCB2, {0x01, flags}});
    return Observation{Band::Ble, t, a};
}
}  // namespace

TEST(CoTravel, TrackerWatchEscalatesOnlyASeparatedFollower) {
    for (const uint8_t flags : {uint8_t{0x00}, uint8_t{0x01}}) {
        TrackerWatchSubmode m;
        LastSink sink;
        totem::hal::SimMotionHub hub;
        uint64_t t = 1000;
        m.onObservation(dult(flags, t), sink);
        for (int i = 0; i < 60; ++i) {
            t += 35000;
            hub.inject({MotionKind::Pdr, t, 1000, 0});
            std::vector<MotionEvent> evs;
            hub.poll(evs);
            for (const auto& e : evs) m.onMotion(e);
            m.onObservation(dult(flags, t), sink);
            m.tick(t, sink);
        }
        if (flags & 1) {
            EXPECT_TRUE(sink.all.empty());  // near its owner: never reported, never escalated
        } else {
            ASSERT_EQ(sink.all.size(), 61u);
            EXPECT_FALSE(sink.all.front().coTravel);  // still reported at once, just not escalated
            EXPECT_TRUE(sink.all.back().coTravel);
            EXPECT_EQ(sink.all.back().hits, 61u);
            EXPECT_EQ(sink.all.back().label, sink.all.front().label);
        }
    }
}

TEST(CoTravel, AFewHundredFakesBetweenSightingsDoNotHideAFollower) {
    Walker w;
    uint32_t fake = 0;
    const auto flood = [&] {
        for (int i = 0; i < 400; ++i) w.c.onSighting(macOf(++fake), w.t);
    };
    // Flooded before every sighting, with no quiet spell for the tag to build up rank.
    w.walk(3600, [&](int m) {
        if (m % 60 != 0) return false;
        flood();
        return true;
    });
    EXPECT_TRUE(w.hit());
}
