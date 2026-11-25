#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "core/crypto/mlkem768.h"
#include "core/crypto/xwing.hpp"
#include "fixtures/seeded_entropy.hpp"
#include "fixtures/xwing_owner.hpp"

using namespace totem::crypto;
using totem::fixtures::XWingOwner;
using Bytes = std::vector<uint8_t>;

namespace {

using Case = std::map<std::string, std::string>;

// Official vectors, see tests/vectors/make_vectors.py for the sources.
std::vector<Case> load(const std::string& name) {
    std::ifstream f(std::string(TOTEM_TEST_VECTORS) + "/" + name);
    std::vector<Case> cases;
    Case cur;
    for (std::string line; std::getline(f, line);) {
        if (line.rfind("#", 0) == 0) continue;
        const auto eq = line.find(" = ");
        if (eq != std::string::npos) cur[line.substr(0, eq)] = line.substr(eq + 3);
        else if (!cur.empty()) cases.push_back(std::move(cur)), cur.clear();
    }
    if (!cur.empty()) cases.push_back(std::move(cur));
    return cases;
}

Bytes unhex(const std::string& s) {
    Bytes out;
    for (size_t i = 0; i + 1 < s.size(); i += 2)
        out.push_back(static_cast<uint8_t>(std::stoi(s.substr(i, 2), nullptr, 16)));
    return out;
}

template <size_t N>
std::array<uint8_t, N> arr(const Bytes& b) {
    std::array<uint8_t, N> a{};
    EXPECT_EQ(b.size(), N);
    std::copy_n(b.begin(), std::min(N, b.size()), a.begin());
    return a;
}

template <size_t N>
Bytes vec(const std::array<uint8_t, N>& a) { return {a.begin(), a.end()}; }

// Replays the vector's eseed as the entropy source, so the real encapsulation path is what is tested.
class ReplayEntropy final : public IEntropy {
public:
    explicit ReplayEntropy(Bytes b) : bytes_(std::move(b)) {}
    bool fill(uint8_t* out, std::size_t n) override {
        if (n > bytes_.size() - used_) return false;
        std::copy_n(bytes_.begin() + static_cast<long>(used_), n, out);
        used_ += n;
        return true;
    }
    std::size_t used() const { return used_; }

private:
    Bytes bytes_;
    std::size_t used_ = 0;
};

Key32 seedOf(uint8_t fill) {
    Key32 k{};
    k.fill(fill);
    return k;
}

// Little-endian u-coordinates of the small-order points and their non-canonical forms (RFC 7748
// masks the top bit, so 2^255 + u is the same point).
std::vector<Bytes> lowOrderPoints() {
    Bytes zero(32, 0), one(32, 0), pm1(32, 0xFF), p(32, 0xFF), pp1(32, 0xFF);
    one[0] = 1;
    pm1[0] = 0xEC, pm1[31] = 0x7F;
    p[0] = 0xED, p[31] = 0x7F;
    pp1[0] = 0xEE, pp1[31] = 0x7F;
    Bytes zeroHigh = zero, oneHigh = one;
    zeroHigh[31] = oneHigh[31] = 0x80;
    return {zero, one, pm1, p, pp1, zeroHigh, oneHigh,
            unhex("e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800"),
            unhex("5f9c95bca3508c24b1d0b1559c83ef5b04445cc4581c8e86d8224eddd09f1157")};
}

}  // namespace

TEST(XWing, DraftVectorsEncapsulate) {
    const auto cases = load("xwing_draft11.txt");
    ASSERT_EQ(cases.size(), 3u);
    for (const auto& c : cases) {
        ReplayEntropy e(unhex(c.at("eseed")));
        XWingCiphertext ct{};
        Key32 ss{};
        ASSERT_TRUE(xwingEncapsulate(ct, ss, unhex(c.at("pk")), e));
        EXPECT_EQ(vec(ct), unhex(c.at("ct")));
        EXPECT_EQ(vec(ss), unhex(c.at("ss")));
        EXPECT_EQ(e.used(), 64u);
    }
}

// The fixture owner that the other tests rely on is itself held to the draft.
TEST(XWing, DraftVectorsOwnerSide) {
    const auto cases = load("xwing_draft11.txt");
    ASSERT_EQ(cases.size(), 3u);
    for (const auto& c : cases) {
        const XWingOwner owner(arr<32>(unhex(c.at("sk"))));
        ASSERT_TRUE(owner.ok());
        EXPECT_EQ(owner.publicKey(), unhex(c.at("pk")));
        EXPECT_EQ(vec(owner.decapsulate(arr<kXWingCiphertextLen>(unhex(c.at("ct"))))),
                  unhex(c.at("ss")));
    }
}

TEST(XWing, AcvpMlKem768Encapsulation) {
    int seen = 0;
    for (const auto& c : load("mlkem768_acvp.txt")) {
        if (c.at("fn") != "encapsulation") continue;
        ++seen;
        Bytes ct(1088), ss(32);
        const Bytes ek = unhex(c.at("ek")), m = unhex(c.at("m"));
        ASSERT_EQ(ek.size(), 1184u);
        ASSERT_EQ(m.size(), 32u);
        ASSERT_EQ(totem_mlkem768_encaps(ct.data(), ss.data(), ek.data(), m.data()), 0);
        EXPECT_EQ(ct, unhex(c.at("c")));
        EXPECT_EQ(ss, unhex(c.at("k")));
    }
    EXPECT_EQ(seen, 25);
}

TEST(XWing, AcvpMlKem768EncapsulationKeyCheck) {
    int seen = 0, refused = 0;
    for (const auto& c : load("mlkem768_acvp.txt")) {
        if (c.at("fn") != "encapsulationKeyCheck") continue;
        ++seen;
        const bool good = c.at("testPassed") == "01";
        refused += good ? 0 : 1;
        Bytes ct(1088), ss(32), m(32, 1);
        const Bytes ek = unhex(c.at("ek"));
        EXPECT_EQ(totem_mlkem768_encaps(ct.data(), ss.data(), ek.data(), m.data()) == 0, good);
        // The same refusal through the only path the firmware uses.
        Bytes pk = ek;
        const Key32 x = x25519PublicKey(seedOf(5));
        pk.insert(pk.end(), x.begin(), x.end());
        totem::fixtures::SeededEntropy e(1);
        XWingCiphertext xct{};
        Key32 xss{};
        EXPECT_EQ(xwingEncapsulate(xct, xss, pk, e), good);
    }
    EXPECT_EQ(seen, 10);
    EXPECT_GT(refused, 0);
}

TEST(XWing, AcvpMlKem768OwnerSide) {
    int keygen = 0, decaps = 0;
    for (const auto& c : load("mlkem768_acvp.txt")) {
        if (c.at("fn") == "keyGen") {
            ++keygen;
            Bytes pk(1184), sk(2400), dz = unhex(c.at("d") + c.at("z"));
            ASSERT_EQ(totem_owner_mlkem768_keypair(pk.data(), sk.data(), dz.data()), 0);
            EXPECT_EQ(pk, unhex(c.at("ek")));
            EXPECT_EQ(sk, unhex(c.at("dk")));
        } else if (c.at("fn") == "decapsulation") {
            ++decaps;
            Bytes ss(32);
            const Bytes ct = unhex(c.at("c")), sk = unhex(c.at("dk"));
            ASSERT_EQ(totem_owner_mlkem768_decaps(ss.data(), ct.data(), sk.data()), 0);
            EXPECT_EQ(ss, unhex(c.at("k")));
        }
    }
    EXPECT_EQ(keygen, 5);
    EXPECT_EQ(decaps, 10);
}

TEST(XWing, RoundTripsAndIsFreshEachTime) {
    const XWingOwner owner(seedOf(7));
    totem::fixtures::SeededEntropy e(1);
    XWingCiphertext a{}, b{};
    Key32 sa{}, sb{};
    ASSERT_TRUE(xwingEncapsulate(a, sa, owner.publicKey(), e));
    ASSERT_TRUE(xwingEncapsulate(b, sb, owner.publicKey(), e));
    EXPECT_NE(a, b);
    EXPECT_NE(sa, sb);
    EXPECT_EQ(owner.decapsulate(a), sa);
    EXPECT_EQ(owner.decapsulate(b), sb);
    EXPECT_NE(XWingOwner(seedOf(8)).decapsulate(a), sa);
}

// Both halves must count: changing either half of the ciphertext changes the secret.
TEST(XWing, EitherHalfChangesTheSecret) {
    const XWingOwner owner(seedOf(7));
    totem::fixtures::SeededEntropy e(1);
    XWingCiphertext ct{};
    Key32 ss{};
    ASSERT_TRUE(xwingEncapsulate(ct, ss, owner.publicKey(), e));
    for (std::size_t at : {std::size_t{0}, std::size_t{1087}, std::size_t{1088}, std::size_t{1100}}) {
        auto bad = ct;
        bad[at] ^= 1;
        EXPECT_NE(owner.decapsulate(bad), ss) << at;
    }
}

TEST(XWing, RefusesWrongKeyLength) {
    const XWingOwner owner(seedOf(7));
    for (std::size_t n : {0u, 32u, 1184u, 1215u, 1217u, 2400u}) {
        Bytes pk = owner.publicKey();
        pk.resize(n, 1);
        totem::fixtures::SeededEntropy e(1);
        XWingCiphertext ct{};
        Key32 ss = seedOf(9);
        EXPECT_FALSE(xwingEncapsulate(ct, ss, pk, e)) << n;
        EXPECT_EQ(ss, Key32{}) << n;
    }
}

TEST(XWing, RefusesALowOrderX25519Half) {
    const XWingOwner owner(seedOf(7));
    for (const auto& point : lowOrderPoints()) {
        Bytes pk = owner.publicKey();
        std::copy(point.begin(), point.end(), pk.begin() + 1184);
        totem::fixtures::SeededEntropy e(1);
        XWingCiphertext ct{};
        Key32 ss = seedOf(9);
        EXPECT_FALSE(xwingEncapsulate(ct, ss, pk, e));
        EXPECT_EQ(ss, Key32{});
        EXPECT_EQ(ct, XWingCiphertext{});
    }
}

TEST(XWing, RefusesWhenEntropyIsNotReady) {
    const XWingOwner owner(seedOf(7));
    totem::fixtures::FailingEntropy dead;
    ReplayEntropy partial(Bytes(63, 1));  // one byte short of a full seed
    for (IEntropy* e : {static_cast<IEntropy*>(&dead), static_cast<IEntropy*>(&partial)}) {
        XWingCiphertext ct{};
        Key32 ss = seedOf(9);
        EXPECT_FALSE(xwingEncapsulate(ct, ss, owner.publicKey(), *e));
        EXPECT_EQ(ss, Key32{});
        EXPECT_EQ(ct, XWingCiphertext{});
    }
}
