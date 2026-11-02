#include <gtest/gtest.h>

#include <string>

#include "core/mesh/contact_card.hpp"

using namespace totem::mesh;

namespace {

PublicKey testPub() {
    PublicKey pub{};
    pub[0] = 0xAB;
    pub[31] = 0xCD;
    return pub;
}

// Round trips use a self-consistent id: decodeCard rejects cards whose id != peerIdOf(pub).
std::vector<uint8_t> goodCard(const std::string& name = "Dalia") {
    PublicKey pub = testPub();
    return encodeCard(pub, peerIdOf(pub), name);
}

}  // namespace

TEST(ContactCard, RoundTripAndMalformed) {
    PublicKey pub = testPub();
    PeerId id = peerIdOf(pub);
    auto card = encodeCard(pub, id, "Dalia");
    auto c = decodeCard(card);
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->pub, pub);
    EXPECT_EQ(c->pub[0], 0xAB);
    EXPECT_EQ(c->id, id);
    EXPECT_EQ(c->name, "Dalia");
    EXPECT_EQ(c->trust, Trust::Unverified);
    EXPECT_FALSE(decodeCard({0x00, 0x01}).has_value());
}

TEST(ContactCard, EmptyNameRoundTrips) {
    auto c = decodeCard(goodCard(""));
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->name, "");
}

TEST(ContactCard, MaxLengthNameRoundTrips) {
    std::string name(kMaxCardName, 'x');
    auto card = goodCard(name);
    ASSERT_FALSE(card.empty());
    auto c = decodeCard(card);
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->name, name);
}

TEST(ContactCard, EncodeRejectsOverLongName) {
    std::string name(kMaxCardName + 1, 'x');
    EXPECT_TRUE(goodCard(name).empty());
}

TEST(ContactCard, EmptyAndEveryTruncationIsRejected) {
    EXPECT_FALSE(decodeCard({}).has_value());
    auto card = goodCard();
    for (size_t n = 0; n < card.size(); ++n) {
        std::vector<uint8_t> cut(card.begin(), card.begin() + n);
        EXPECT_FALSE(decodeCard(cut).has_value()) << "truncated to " << n;
    }
}

TEST(ContactCard, TrailingBytesRejected) {
    auto card = goodCard();
    card.push_back(0x00);
    EXPECT_FALSE(decodeCard(card).has_value());
}

TEST(ContactCard, WrongRecordTypeRejected) {
    auto card = goodCard();
    // Type string starts at offset 3 ("totem.dev:contact"); corrupt its last byte.
    card[3 + 16] ^= 0x01;
    EXPECT_FALSE(decodeCard(card).has_value());
}

TEST(ContactCard, WrongTnfOrFlagsRejected) {
    auto card = goodCard();
    auto wellKnown = card;
    wellKnown[0] = (wellKnown[0] & ~0x07) | 0x01;  // TNF = well-known
    EXPECT_FALSE(decodeCard(wellKnown).has_value());
    auto notSr = card;
    notSr[0] &= ~0x10;  // clear SR
    EXPECT_FALSE(decodeCard(notSr).has_value());
}

TEST(ContactCard, WrongTypeLengthRejected) {
    auto card = goodCard();
    card[1] = 5;
    EXPECT_FALSE(decodeCard(card).has_value());
}

TEST(ContactCard, WrongVersionRejected) {
    auto card = goodCard();
    card[3 + 17] = static_cast<uint8_t>(kCardVersion + 1);  // inner version byte
    EXPECT_FALSE(decodeCard(card).has_value());
}

TEST(ContactCard, NameLenExceedingRemainingRejected) {
    auto card = goodCard("Dalia");
    // name_len byte is the last byte before the name: payload offset 1+32+6 = 39.
    card[3 + 17 + 39] = 200;  // claims far more than the 5 bytes present
    EXPECT_FALSE(decodeCard(card).has_value());
}

TEST(ContactCard, NameLenShorterThanRemainingRejected) {
    auto card = goodCard("Dalia");
    card[3 + 17 + 39] = 2;  // leaves 3 stray bytes inside the payload
    EXPECT_FALSE(decodeCard(card).has_value());
}

TEST(ContactCard, PayloadLenLyingRejected) {
    auto card = goodCard();
    card[2] = static_cast<uint8_t>(card[2] + 10);  // claims more payload than present
    EXPECT_FALSE(decodeCard(card).has_value());
    card = goodCard();
    card[2] = 10;  // shorter than the fixed fields
    EXPECT_FALSE(decodeCard(card).has_value());
}

TEST(ContactCard, IdNotMatchingPublicKeyRejected) {
    PublicKey pub = testPub();
    PeerId bad = peerIdOf(pub);
    bad[0] ^= 0xFF;
    EXPECT_FALSE(decodeCard(encodeCard(pub, bad, "Mallory")).has_value());
}
