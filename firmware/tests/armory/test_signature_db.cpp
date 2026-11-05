#include <gtest/gtest.h>

#include "core/armory/signature_db.hpp"

using namespace totem::armory;

namespace {
Signature dji() {
    Signature s;
    s.vendor = "DJI";
    s.category = Category::Drone;
    s.ouiPrefixes = {{0x60, 0x60, 0x1F}};
    s.companyIds = {0x1234};
    s.serviceUuids = {0xFDAA};
    s.nameSubstrings = {"mavic"};
    return s;
}
}  // namespace

TEST(SignatureDb, MatchesEachFieldAndMisses) {
    SignatureDb db;
    db.add(dji());

    BleAdv byOui;
    byOui.addr = {0x60, 0x60, 0x1F, 0x01, 0x02, 0x03};
    BleAdv byCompany;
    byCompany.addr = {0xAA, 0xBB, 0xCC, 0x01, 0x02, 0x03};
    byCompany.companyId = 0x1234;
    BleAdv byUuid;
    byUuid.addr = {0xAA, 0xBB, 0xCC, 0x01, 0x02, 0x03};
    byUuid.serviceUuids = {0x180F, 0xFDAA};
    BleAdv byName;
    byName.addr = {0xAA, 0xBB, 0xCC, 0x01, 0x02, 0x03};
    byName.name = "DJI Mavic 3";

    for (const BleAdv* adv : {&byOui, &byCompany, &byUuid, &byName}) {
        auto m = db.match(*adv);
        ASSERT_TRUE(m.has_value());
        EXPECT_EQ(m->vendor, "DJI");
        EXPECT_EQ(m->category, Category::Drone);
    }

    BleAdv none;
    none.addr = {0xAA, 0xBB, 0xCC, 0x01, 0x02, 0x03};
    none.companyId = 0x9999;
    none.serviceUuids = {0x180F};
    none.name = "Fitness Band";
    EXPECT_FALSE(db.match(none).has_value());

    // Case-insensitive name match, both directions.
    BleAdv upper = none;
    upper.name = "MAVIC AIR";
    EXPECT_TRUE(db.match(upper).has_value());
    BleAdv lower = none;
    lower.name = "my mavic";
    EXPECT_TRUE(db.match(lower).has_value());
}

TEST(SignatureDb, EmptyFieldsNeverCrashOrMatch) {
    SignatureDb db;
    db.add(dji());
    BleAdv empty;  // zero MAC, no name, no uuids, no companyId, no mfr data
    EXPECT_FALSE(db.match(empty).has_value());

    // A signature with empty match lists must never match anything.
    SignatureDb db2;
    Signature blank;
    blank.vendor = "Blank";
    db2.add(blank);
    EXPECT_FALSE(db2.match(empty).has_value());
    WifiFrame wf;
    EXPECT_FALSE(db2.match(wf).has_value());

    // An empty needle must not match every name.
    SignatureDb db3;
    Signature emptyNeedle;
    emptyNeedle.vendor = "X";
    emptyNeedle.nameSubstrings = {""};
    db3.add(emptyNeedle);
    BleAdv named;
    named.name = "anything";
    EXPECT_FALSE(db3.match(named).has_value());
}

TEST(SignatureDb, WifiMatchesOuiOnAddr2ThenAddr1) {
    SignatureDb db;
    db.add(dji());

    WifiFrame tx;  // transmitter is DJI
    tx.addr2 = {0x60, 0x60, 0x1F, 0x01, 0x02, 0x03};
    EXPECT_TRUE(db.match(tx).has_value());

    WifiFrame rx;  // only receiver is DJI
    rx.addr1 = {0x60, 0x60, 0x1F, 0x01, 0x02, 0x03};
    auto m = db.match(rx);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->vendor, "DJI");

    WifiFrame miss;
    miss.addr1 = {0xAA, 0xBB, 0xCC, 0, 0, 1};
    miss.addr2 = {0xAA, 0xBB, 0xCC, 0, 0, 2};
    EXPECT_FALSE(db.match(miss).has_value());
}

TEST(SignatureDb, FirstSignatureWinsInOrder) {
    SignatureDb db;
    Signature a;
    a.vendor = "A";
    a.category = Category::Camera;
    a.ouiPrefixes = {{1, 2, 3}};
    Signature b;
    b.vendor = "B";
    b.category = Category::Tracker;
    b.ouiPrefixes = {{1, 2, 3}};
    db.add(a);
    db.add(b);
    BleAdv adv;
    adv.addr = {1, 2, 3, 4, 5, 6};
    EXPECT_EQ(db.match(adv)->vendor, "A");
}

TEST(SignatureDb, FieldPriorityOuiBeforeCompanyBeforeUuidBeforeName) {
    // Two vendors: V1 matches only by name, V2 only by OUI. An adv hitting both
    // must resolve to the OUI vendor even though V1 was added first.
    SignatureDb db;
    Signature v1;
    v1.vendor = "V1";
    v1.nameSubstrings = {"cam"};
    Signature v2;
    v2.vendor = "V2";
    v2.ouiPrefixes = {{9, 9, 9}};
    db.add(v1);
    db.add(v2);
    BleAdv adv;
    adv.addr = {9, 9, 9, 0, 0, 0};
    adv.name = "cam";
    EXPECT_EQ(db.match(adv)->vendor, "V2");
}

TEST(SignatureDb, SeededContainsResearchVendors) {
    const SignatureDb db = SignatureDb::seeded();

    BleAdv dji;
    dji.addr = {0x60, 0x60, 0x1F, 0x11, 0x22, 0x33};
    auto m = db.match(dji);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->vendor, "DJI");
    EXPECT_EQ(m->category, Category::Drone);

    BleAdv dji2;
    dji2.addr = {0x34, 0xD2, 0x62, 0x11, 0x22, 0x33};
    EXPECT_EQ(db.match(dji2)->vendor, "DJI");

    BleAdv flock;
    flock.name = "Flock-A1B2";
    m = db.match(flock);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->vendor, "Flock Safety");
    EXPECT_EQ(m->category, Category::Camera);

    BleAdv axonCompany;
    axonCompany.companyId = 0x034D;
    m = db.match(axonCompany);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->vendor, "Axon");
    EXPECT_EQ(m->category, Category::Bodycam);

    BleAdv axonUuid;
    axonUuid.serviceUuids = {0xFC81};
    m = db.match(axonUuid);
    ASSERT_TRUE(m.has_value());
    EXPECT_EQ(m->vendor, "Axon");

    BleAdv axonOui;
    axonOui.addr = {0x00, 0x25, 0xDF, 1, 2, 3};
    EXPECT_EQ(db.match(axonOui)->vendor, "Axon");

    BleAdv ring;
    ring.name = "Ring Doorbell";
    EXPECT_EQ(db.match(ring)->category, Category::Camera);

    BleAdv meta;
    meta.name = "Ray-Ban Meta";
    EXPECT_EQ(db.match(meta)->category, Category::Glasses);

    BleAdv parrot;
    parrot.name = "Parrot Anafi";
    EXPECT_EQ(db.match(parrot)->vendor, "Parrot");
    BleAdv skydio;
    skydio.name = "Skydio X2";
    EXPECT_EQ(db.match(skydio)->vendor, "Skydio");

    BleAdv benign;
    benign.addr = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    benign.name = "JBL Speaker";
    EXPECT_FALSE(db.match(benign).has_value());

    WifiFrame wf;
    wf.addr2 = {0x60, 0x60, 0x1F, 1, 2, 3};
    EXPECT_EQ(db.match(wf)->vendor, "DJI");
}

TEST(SignatureDb, OuiMatchesOnlyOnPublicAddress) {
    SignatureDb db;
    db.add(dji());

    BleAdv adv;
    adv.addr = {0x60, 0x60, 0x1F, 0x01, 0x02, 0x03};  // DJI OUI in the address bytes

    // Public: the OUI identifies the vendor.
    adv.addrType = BleAddrType::Public;
    ASSERT_TRUE(db.match(adv).has_value());
    EXPECT_EQ(db.match(adv)->vendor, "DJI");

    // Random: the top address bits are randomized, so an OUI "hit" is a false positive -- skipped.
    for (auto t : {BleAddrType::RandomStatic, BleAddrType::RandomResolvable,
                   BleAddrType::RandomNonResolvable}) {
        adv.addrType = t;
        EXPECT_FALSE(db.match(adv).has_value());
    }

    // Payload fields still identify a random-address device: company id hits regardless of type.
    adv.companyId = 0x1234;
    EXPECT_EQ(db.match(adv)->vendor, "DJI");
}
