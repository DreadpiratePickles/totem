#include <gtest/gtest.h>

#include "core/armory/signature_db.hpp"
#include "core/armory/watchlist.hpp"

using namespace totem::armory;

namespace {
BleAdv blank() {
    BleAdv a;
    a.addr = {0xAA, 0xBB, 0xCC, 0x01, 0x02, 0x03};
    return a;
}
}  // namespace

TEST(Watchlist, MatchesByEachFieldReturnsTag) {
    Watchlist w;
    {
        WatchEntry e;
        e.oui = std::array<uint8_t, 3>{0x11, 0x22, 0x33};
        e.tag = "oui-tgt";
        w.add(e);
    }
    {
        WatchEntry e;
        e.mac = Mac{0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x01};
        e.tag = "mac-tgt";
        w.add(e);
    }
    {
        WatchEntry e;
        e.name = "Spy-Cam";
        e.tag = "name-tgt";
        w.add(e);
    }
    {
        WatchEntry e;
        e.uuid = 0xFDAA;
        e.tag = "uuid-tgt";
        w.add(e);
    }
    {
        WatchEntry e;
        e.companyId = 0x1234;
        e.tag = "co-tgt";
        w.add(e);
    }

    BleAdv byOui = blank();
    byOui.addr = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    EXPECT_EQ(w.matches(byOui), std::optional<std::string>("oui-tgt"));

    BleAdv byMac = blank();
    byMac.addr = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x01};
    EXPECT_EQ(w.matches(byMac), std::optional<std::string>("mac-tgt"));

    // Differs from the watched MAC in the last byte: full-MAC must NOT match.
    BleAdv nearMac = blank();
    nearMac.addr = {0xDE, 0xAD, 0xBE, 0xEF, 0x00, 0x02};
    EXPECT_EQ(w.matches(nearMac), std::nullopt);

    BleAdv byName = blank();
    byName.name = "my SPY-cam 3";  // case-insensitive
    EXPECT_EQ(w.matches(byName), std::optional<std::string>("name-tgt"));

    BleAdv byUuid = blank();
    byUuid.serviceUuids = {0x1800, 0xFDAA};
    EXPECT_EQ(w.matches(byUuid), std::optional<std::string>("uuid-tgt"));

    BleAdv byCo = blank();
    byCo.companyId = 0x1234;
    EXPECT_EQ(w.matches(byCo), std::optional<std::string>("co-tgt"));

    EXPECT_EQ(w.matches(blank()), std::nullopt);
}

TEST(Watchlist, EmptyEntryAndEmptyListNeverMatch) {
    Watchlist w;
    EXPECT_EQ(w.matches(blank()), std::nullopt);
    WatchEntry empty;
    empty.tag = "nothing";
    w.add(empty);
    EXPECT_EQ(w.matches(blank()), std::nullopt);
}

TEST(Watchlist, FirstMatchingEntryWins) {
    Watchlist w;
    WatchEntry a;
    a.companyId = 0x1234;
    a.tag = "first";
    WatchEntry b;
    b.companyId = 0x1234;
    b.tag = "second";
    w.add(a);
    w.add(b);
    BleAdv adv = blank();
    adv.companyId = 0x1234;
    EXPECT_EQ(w.matches(adv), std::optional<std::string>("first"));
}

TEST(Watchlist, SharesMatcherWithSignatureDb) {
    Signature s;
    s.vendor = "V";
    s.category = Category::Tracker;
    s.serviceUuids = {0xFDAA};
    SignatureDb db;
    db.add(s);

    WatchEntry e;
    e.uuid = 0xFDAA;
    e.tag = "t";
    Watchlist w;
    w.add(e);

    BleAdv adv = blank();
    adv.serviceUuids = {0xFDAA};
    EXPECT_TRUE(db.match(adv).has_value());
    EXPECT_TRUE(w.matches(adv).has_value());

    // Same name semantics: case-insensitive on both sides.
    Signature n;
    n.vendor = "N";
    n.nameSubstrings = {"Flock"};
    SignatureDb db2;
    db2.add(n);
    WatchEntry ne;
    ne.name = "Flock";
    ne.tag = "n";
    Watchlist w2;
    w2.add(ne);
    BleAdv nadv = blank();
    nadv.name = "FLOCK-123";
    EXPECT_TRUE(db2.match(nadv).has_value());
    EXPECT_TRUE(w2.matches(nadv).has_value());
}

TEST(Watchlist, OuiTargetMatchesOnlyPublicButFullMacMatchesAnyType) {
    Watchlist w;
    WatchEntry oui;
    oui.oui = std::array<uint8_t, 3>{0x60, 0x60, 0x1F};
    oui.tag = "oui";
    w.add(oui);
    WatchEntry mac;
    mac.mac = Mac{0x60, 0x60, 0x1F, 0x0A, 0x0B, 0x0C};
    mac.tag = "mac";
    w.add(mac);

    BleAdv adv;
    adv.addr = {0x60, 0x60, 0x1F, 0x0A, 0x0B, 0x0C};

    adv.addrType = BleAddrType::Public;
    EXPECT_EQ(w.matches(adv), "oui");  // OUI entry wins (inserted first) on a public address

    // Random address: the OUI target no longer applies, but the exact full-MAC target still does.
    adv.addrType = BleAddrType::RandomResolvable;
    EXPECT_EQ(w.matches(adv), "mac");
}

TEST(Watchlist, IsBounded) {
    Watchlist w;
    for (size_t i = 0; i < Watchlist::kMaxEntries; ++i) {
        WatchEntry e;
        e.companyId = static_cast<uint16_t>(i);
        EXPECT_TRUE(w.add(std::move(e)));
    }
    WatchEntry extra;
    extra.companyId = 1;
    EXPECT_FALSE(w.add(std::move(extra)));
    EXPECT_EQ(w.size(), Watchlist::kMaxEntries);
}
