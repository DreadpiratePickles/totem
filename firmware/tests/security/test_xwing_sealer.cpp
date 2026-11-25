#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <new>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

#include "core/crypto/primitives.hpp"
#include "core/crypto/xwing.hpp"
#include "core/security/real_sealer.hpp"
#include "core/security/sealed_log.hpp"
#include "core/security/xwing_sealer.hpp"
#include "fixtures/seeded_entropy.hpp"
#include "fixtures/xwing_owner.hpp"

using namespace totem::security;
using totem::crypto::IEntropy;
using totem::crypto::Key32;
using totem::fixtures::FailingEntropy;
using totem::fixtures::SeededEntropy;
using totem::fixtures::XWingOwner;
using Bytes = std::vector<uint8_t>;

namespace {

constexpr std::size_t kHeader = XWingSealer::kSegmentHeaderLen;
constexpr uint32_t kMaxRecords = XWingSealer::kMaxRecordsPerSegment;

Bytes bytes(const std::string& s) { return {s.begin(), s.end()}; }

void putU32(Bytes& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
}

uint32_t getU32(const Bytes& b, std::size_t at) {
    return static_cast<uint32_t>(b.at(at)) | static_cast<uint32_t>(b.at(at + 1)) << 8 |
           static_cast<uint32_t>(b.at(at + 2)) << 16 | static_cast<uint32_t>(b.at(at + 3)) << 24;
}

std::vector<Bytes> entriesOf(const Bytes& exported) {
    std::vector<Bytes> out;
    for (std::size_t off = 0; off + 4 <= exported.size();) {
        const uint32_t len = getU32(exported, off);
        off += 4;
        if (off + len > exported.size()) return {};
        out.emplace_back(exported.begin() + static_cast<long>(off),
                         exported.begin() + static_cast<long>(off + len));
        off += len;
    }
    return out;
}

Bytes hash32(const Bytes& in) {
    const auto h = totem::crypto::blake2b(in);
    return {h.begin(), h.begin() + 32};
}

Key32 segmentKey(const XWingOwner& owner, const Bytes& header) {
    totem::crypto::XWingCiphertext ct{};
    std::copy(header.begin() + 6, header.end(), ct.begin());
    const Key32 ss = owner.decapsulate(ct);
    Bytes in = bytes("TOTEM-segment-key/v1");
    in.insert(in.end(), ss.begin(), ss.end());
    in.insert(in.end(), header.begin(), header.end());
    in.insert(in.end(), owner.publicKey().begin(), owner.publicKey().end());
    const Bytes h = hash32(in);
    Key32 key{};
    std::copy(h.begin(), h.end(), key.begin());
    return key;
}

std::optional<Bytes> openRecord(const Key32& key, const Bytes& header, uint32_t index,
                                const Bytes& rec, uint8_t adAlg = 0x02) {
    if (rec.size() < 18) return std::nullopt;
    totem::crypto::Nonce24 nonce{};
    for (int i = 0; i < 4; ++i) nonce[static_cast<std::size_t>(i)] = static_cast<uint8_t>(index >> (8 * i));
    Bytes ad{adAlg, 0x02};
    putU32(ad, index);
    const Bytes hh = hash32(header);
    ad.insert(ad.end(), hh.begin(), hh.end());
    totem::crypto::Mac16 mac{};
    std::copy_n(rec.begin() + 2, 16, mac.begin());
    Bytes out;
    if (!totem::crypto::aeadUnlock(out, key, nonce, ad, mac, {rec.begin() + 18, rec.end()}))
        return std::nullopt;
    return out;
}

// Off-device reader: every entry must be 0x02, segments must count up from 0, every record must
// authenticate at its position. Anything else fails the whole log.
std::optional<std::vector<Bytes>> ownerOpen(const XWingOwner& owner, const std::vector<Bytes>& entries) {
    std::vector<Bytes> plain;
    std::optional<Bytes> header;
    Key32 key{};
    uint32_t segment = 0, index = 0;
    for (const Bytes& e : entries) {
        if (e.size() < 2 || e[0] != 0x02) return std::nullopt;
        if (e[1] == 0x01) {
            if (e.size() != kHeader || getU32(e, 2) != segment++) return std::nullopt;
            header = e;
            key = segmentKey(owner, e);
            index = 0;
        } else if (e[1] == 0x02 && header) {
            auto p = openRecord(key, *header, index++, e);
            if (!p) return std::nullopt;
            plain.push_back(std::move(*p));
        } else {
            return std::nullopt;
        }
    }
    return plain;
}

Key32 filled(uint8_t v) {
    Key32 k{};
    k.fill(v);
    return k;
}

// Fails from the nth fill on (0 = always).
class FlakyEntropy final : public IEntropy {
public:
    explicit FlakyEntropy(int good) : good_(good) {}
    bool fill(uint8_t* out, std::size_t n) override {
        ++calls;
        if (good_ <= 0) return false;
        --good_;
        return inner_.fill(out, n);
    }
    void recover() { good_ = 1000; }
    int calls = 0;

private:
    int good_;
    SeededEntropy inner_{1};
};

struct Rig {
    XWingOwner owner{filled(0x44)};
    SeededEntropy entropy{1};
    XWingSealer sealer{entropy};
    SealedLog log{sealer, owner.publicKey()};
    void add(int n) {
        for (int i = 0; i < n; ++i)
            ASSERT_EQ(log.append(bytes("record " + std::to_string(log.count()))), SealedLog::Append::Ok);
    }
    std::vector<Bytes> entries() const { return entriesOf(log.exportBlob()); }
};

template <class T>
concept HasOpen = requires(T& t, Bytes v) { t.open(v); };
template <class T>
concept HasDecrypt = requires(T& t, Bytes v) { t.decrypt(v); };
template <class T>
concept HasUnseal = requires(T& t, Bytes v) { t.unseal(v); };
template <class T>
concept HasKey = requires(T& t) { t.key(); };

}  // namespace

TEST(XWingSealer, NoWayBackToPlaintext) {
    static_assert(!HasOpen<XWingSealer> && !HasDecrypt<XWingSealer> && !HasUnseal<XWingSealer>);
    static_assert(!HasKey<XWingSealer>);
    static_assert(!HasOpen<ISealer> && !HasDecrypt<ISealer> && !HasUnseal<ISealer>);
    static_assert(!HasOpen<SealedLog> && !HasDecrypt<SealedLog> && !HasUnseal<SealedLog>);
    static_assert(!std::is_copy_constructible_v<XWingSealer>);  // the key cannot be duplicated
    SUCCEED();
}

TEST(XWingSealer, OneEncapsulationThenRecordsTheOwnerCanOpen) {
    Rig r;
    r.add(3);
    const auto e = r.entries();
    ASSERT_EQ(e.size(), 4u);  // header + 3
    EXPECT_EQ(r.log.count(), 3u);
    EXPECT_EQ(e[0].size(), kHeader);
    EXPECT_EQ(e[0][0], XWingSealer::kAlgXWing);
    EXPECT_EQ(e[1].size(), XWingSealer::kRecordOverhead + bytes("record 0").size());
    const auto p = ownerOpen(r.owner, e);
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(*p, (std::vector<Bytes>{bytes("record 0"), bytes("record 1"), bytes("record 2")}));
}

TEST(XWingSealer, EmptyPlaintextIsARecord) {
    Rig r;
    ASSERT_EQ(r.log.append({}), SealedLog::Append::Ok);
    const auto p = ownerOpen(r.owner, r.entries());
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(*p, std::vector<Bytes>{Bytes{}});
}

TEST(XWingSealer, SegmentsAreBoundedAndRekeyed) {
    Rig r;
    r.add(static_cast<int>(2 * kMaxRecords + 1));
    const auto e = r.entries();
    std::vector<std::size_t> headers;
    for (std::size_t i = 0; i < e.size(); ++i)
        if (e[i][1] == XWingSealer::kKindHeader) headers.push_back(i);
    ASSERT_EQ(headers, (std::vector<std::size_t>{0, kMaxRecords + 1, 2 * (kMaxRecords + 1)}));
    const auto p = ownerOpen(r.owner, e);
    ASSERT_TRUE(p.has_value());
    EXPECT_EQ(p->size(), 2 * kMaxRecords + 1);
    EXPECT_EQ(p->back(), bytes("record " + std::to_string(2 * kMaxRecords)));
    EXPECT_NE(segmentKey(r.owner, e[headers[0]]), segmentKey(r.owner, e[headers[1]]));
}

TEST(XWingSealer, SamePlaintextNeverRepeatsACiphertext) {
    Rig r;
    for (uint32_t i = 0; i < kMaxRecords + 2; ++i)
        ASSERT_EQ(r.log.append(bytes("same")), SealedLog::Append::Ok);
    auto e = r.entries();
    ASSERT_EQ(e.size(), kMaxRecords + 4u);
    std::sort(e.begin(), e.end());
    EXPECT_EQ(std::adjacent_find(e.begin(), e.end()), e.end());
}

TEST(XWingSealer, PlaintextIsNotInTheExport) {
    Rig r;
    const Bytes needle = bytes("NEEDLE-sensitive-marker");
    ASSERT_EQ(r.log.append(needle), SealedLog::Append::Ok);
    const Bytes x = r.log.exportBlob();
    EXPECT_EQ(std::search(x.begin(), x.end(), needle.begin(), needle.end()), x.end());
}

TEST(XWingSealer, WrongOwnerKeyCannotOpen) {
    Rig r;
    r.add(2);
    EXPECT_FALSE(ownerOpen(XWingOwner(filled(0x45)), r.entries()).has_value());
}

TEST(XWingSealer, EveryHeaderByteIsBound) {
    Rig r;
    r.add(1);
    const auto good = r.entries();
    ASSERT_EQ(good.size(), 2u);
    // Straight to the AEAD, so the reader's own structure checks are not what rejects it. The key is
    // the genuine one: this is the associated data alone.
    const Key32 key = segmentKey(r.owner, good[0]);
    ASSERT_TRUE(openRecord(key, good[0], 0, good[1]));
    for (std::size_t i = 0; i < kHeader; ++i) {
        Bytes bad = good[0];
        bad[i] ^= 0x01;
        EXPECT_FALSE(openRecord(key, bad, 0, good[1])) << i;
    }
    // And end to end, where the header also feeds the key: alg, kind, segment, ct_M, ct_X.
    for (std::size_t i : {0u, 1u, 2u, 5u, 6u, 600u, 6u + 1087u, 6u + 1088u, 6u + 1100u}) {
        auto bad = good;
        bad[0][i] ^= 0x01;
        EXPECT_FALSE(ownerOpen(r.owner, bad).has_value()) << i;
    }
}

TEST(XWingSealer, EveryRecordByteIsBound) {
    Rig r;
    r.add(1);
    const auto good = r.entries();
    ASSERT_EQ(good.size(), 2u);
    for (std::size_t i = 0; i < good[1].size(); ++i) {
        auto bad = good;
        bad[1][i] ^= 0x01;
        EXPECT_FALSE(ownerOpen(r.owner, bad).has_value()) << i;
    }
    for (std::size_t n = 0; n < good[1].size(); ++n) {
        auto bad = good;
        bad[1].resize(n);
        EXPECT_FALSE(ownerOpen(r.owner, bad).has_value()) << n;
    }
}

TEST(XWingSealer, RecordsCannotMoveWithinOrBetweenSegments) {
    Rig r;
    r.add(2);
    r.log.closeSegment();
    r.add(2);
    const auto good = r.entries();  // H0 a b H1 c d
    ASSERT_EQ(good.size(), 6u);
    ASSERT_TRUE(ownerOpen(r.owner, good).has_value());

    auto reordered = good;
    std::swap(reordered[1], reordered[2]);
    EXPECT_FALSE(ownerOpen(r.owner, reordered).has_value());

    auto swapped = good;  // same index, other segment
    std::swap(swapped[1], swapped[4]);
    EXPECT_FALSE(ownerOpen(r.owner, swapped).has_value());

    auto spliced = good;  // b moved to follow d
    spliced.erase(spliced.begin() + 2);
    spliced.push_back(good[2]);
    EXPECT_FALSE(ownerOpen(r.owner, spliced).has_value());

    auto headersSwapped = good;
    std::swap(headersSwapped[0], headersSwapped[3]);
    EXPECT_FALSE(ownerOpen(r.owner, headersSwapped).has_value());

    auto segmentsSwapped = std::vector<Bytes>{good[3], good[4], good[5], good[0], good[1], good[2]};
    EXPECT_FALSE(ownerOpen(r.owner, segmentsSwapped).has_value());

    auto duplicated = good;
    duplicated.insert(duplicated.begin() + 2, good[1]);
    EXPECT_FALSE(ownerOpen(r.owner, duplicated).has_value());

    auto deleted = good;  // not the last of its segment, so the next index no longer fits
    deleted.erase(deleted.begin() + 1);
    EXPECT_FALSE(ownerOpen(r.owner, deleted).has_value());

    auto headless = std::vector<Bytes>(good.begin() + 1, good.end());
    EXPECT_FALSE(ownerOpen(r.owner, headless).has_value());
}

TEST(XWingSealer, AlgorithmByteCannotBeDowngraded) {
    Rig r;
    r.add(1);
    const auto good = r.entries();
    ASSERT_EQ(good.size(), 2u);
    const Key32 key = segmentKey(r.owner, good[0]);
    ASSERT_TRUE(openRecord(key, good[0], 0, good[1]));
    EXPECT_FALSE(openRecord(key, good[0], 0, good[1], 0x01));  // authenticated, not just compared
    auto bad = good;
    bad[0][0] = bad[1][0] = RealSealer::kAlgX25519;
    EXPECT_FALSE(ownerOpen(r.owner, bad).has_value());
}

// The chain and the signature cover what the AEAD cannot see: a record missing from the end.
TEST(XWingSealer, SignedExportDetectsTruncationAndReordering) {
    Rig r;
    r.add(3);
    const Key32 seed = filled(0x07);
    const Key32 pub = totem::crypto::ed25519PublicKey(seed);
    const auto verify = [&](const Bytes& b) {
        if (b.size() < 8 + 96 || std::memcmp(b.data(), "TSL1", 4) != 0) return false;
        const auto all = entriesOf({b.begin() + 8, b.end() - 96});
        if (all.size() != getU32(b, 4)) return false;
        Bytes chain = hash32(bytes("TOTEM-sealed-log/v1"));
        for (const auto& e : all) {
            chain.insert(chain.end(), e.begin(), e.end());
            chain = hash32(chain);
        }
        if (!std::equal(chain.begin(), chain.end(), b.end() - 96)) return false;
        Bytes region(b.begin(), b.begin() + 8);
        region.insert(region.end(), chain.begin(), chain.end());
        totem::crypto::Sig64 sig{};
        std::copy(b.end() - 64, b.end(), sig.begin());
        return totem::crypto::ed25519Check(pub, sig, region);
    };
    const Bytes good = r.log.exportSignedBlob(seed);
    ASSERT_TRUE(verify(good));

    const auto rebuild = [&](std::vector<Bytes> es) {  // attacker recomputes everything but the signature
        Bytes out(good.begin(), good.begin() + 4);
        putU32(out, static_cast<uint32_t>(es.size()));
        Bytes chain = hash32(bytes("TOTEM-sealed-log/v1"));
        for (const auto& e : es) {
            putU32(out, static_cast<uint32_t>(e.size()));
            out.insert(out.end(), e.begin(), e.end());
            chain.insert(chain.end(), e.begin(), e.end());
            chain = hash32(chain);
        }
        out.insert(out.end(), chain.begin(), chain.end());
        out.insert(out.end(), good.end() - 64, good.end());
        return out;
    };
    auto e = r.entries();
    ASSERT_EQ(e.size(), 4u);
    ASSERT_TRUE(verify(rebuild(e)));
    auto truncated = e;
    truncated.pop_back();
    EXPECT_TRUE(ownerOpen(r.owner, truncated).has_value());  // the AEAD alone does not notice
    EXPECT_FALSE(verify(rebuild(truncated)));
    std::swap(e[2], e[3]);
    EXPECT_FALSE(verify(rebuild(e)));
    for (std::size_t n = 0; n < good.size(); n += 37)
        EXPECT_FALSE(verify({good.begin(), good.begin() + static_cast<long>(n)})) << n;
}

TEST(XWingSealer, WrongKeyLengthStoresNothing) {
    for (std::size_t n : {0u, 1u, 31u, 32u, 33u, 1120u, 1184u, 1215u, 1217u, 2400u}) {
        SeededEntropy e{1};
        XWingSealer s{e};
        SealedLog log{s, Bytes(n, 9)};
        EXPECT_EQ(log.append(bytes("x")), SealedLog::Append::SealFailed) << n;
        EXPECT_TRUE(log.exportBlob().empty()) << n;
    }
}

TEST(XWingSealer, UnusableOwnerKeyStoresNothing) {
    const XWingOwner owner(filled(0x44));
    Bytes lowOrder = owner.publicKey();
    std::fill(lowOrder.begin() + 1184, lowOrder.end(), uint8_t{0});
    Bytes lowOrderOne = lowOrder;
    lowOrderOne[1184] = 1;
    Bytes badModulus = owner.publicKey();
    std::fill_n(badModulus.begin(), 3, uint8_t{0xFF});  // coefficient 4095 >= q
    for (const Bytes& key : {lowOrder, lowOrderOne, badModulus}) {
        SeededEntropy e{1};
        XWingSealer s{e};
        SealedLog log{s, key};
        EXPECT_EQ(log.append(bytes("x")), SealedLog::Append::SealFailed);
        EXPECT_EQ(log.count(), 0u);
        EXPECT_TRUE(log.exportBlob().empty());
    }
}

TEST(XWingSealer, EntropyFailureFailsClosed) {
    const XWingOwner owner(filled(0x44));
    const Key32 seed = filled(0x07);
    FlakyEntropy e{1};  // enough for one segment
    XWingSealer s{e};
    SealedLog log{s, owner.publicKey()};
    for (uint32_t i = 0; i < kMaxRecords; ++i)
        ASSERT_EQ(log.append(bytes("ok")), SealedLog::Append::Ok);
    const Bytes before = log.exportSignedBlob(seed);
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ(log.append(bytes("lost")), SealedLog::Append::SealFailed);
        EXPECT_EQ(log.exportSignedBlob(seed), before);  // entries, chain and count untouched
    }
    e.recover();
    EXPECT_EQ(log.append(bytes("back")), SealedLog::Append::Ok);
    const auto p = ownerOpen(owner, entriesOf(log.exportBlob()));
    ASSERT_TRUE(p.has_value());  // the failed attempts burned no segment number
    ASSERT_FALSE(p->empty());
    EXPECT_EQ(p->back(), bytes("back"));

    FailingEntropy dead;
    XWingSealer s2{dead};
    SealedLog log2{s2, owner.publicKey()};
    EXPECT_EQ(log2.append(bytes("x")), SealedLog::Append::SealFailed);
    EXPECT_TRUE(log2.exportBlob().empty());
}

TEST(XWingSealer, FullLogRefusesWithoutDamage) {
    const XWingOwner owner(filled(0x44));
    const std::size_t headerCost = 4 + kHeader;
    const std::size_t recordCost = 4 + XWingSealer::kRecordOverhead;
    {
        // One byte short of the first record: nothing stored, no entropy spent.
        FlakyEntropy e{100};
        XWingSealer s{e};
        SealedLog log{s, owner.publicKey(), headerCost + recordCost + 4};
        EXPECT_EQ(log.append(Bytes(5, 1)), SealedLog::Append::Full);
        EXPECT_TRUE(log.exportBlob().empty());
        EXPECT_EQ(e.calls, 0);
        EXPECT_EQ(log.append(Bytes(4, 1)), SealedLog::Append::Ok);
        EXPECT_EQ(log.exportBlob().size(), headerCost + recordCost + 4);
        EXPECT_EQ(log.append({}), SealedLog::Append::Full);
    }
    {
        // A refused record must not use up an index: the next one that fits still opens.
        SeededEntropy e{1};
        XWingSealer s{e};
        SealedLog log{s, owner.publicKey(), headerCost + 2 * (recordCost + 8)};
        ASSERT_EQ(log.append(Bytes(8, 1)), SealedLog::Append::Ok);
        EXPECT_EQ(log.append(Bytes(9, 2)), SealedLog::Append::Full);
        ASSERT_EQ(log.append(Bytes(8, 3)), SealedLog::Append::Ok);
        const auto p = ownerOpen(owner, entriesOf(log.exportBlob()));
        ASSERT_TRUE(p.has_value());
        EXPECT_EQ(*p, (std::vector<Bytes>{Bytes(8, 1), Bytes(8, 3)}));
    }
}

// A sealer that ignores its budget cannot push the log past its bound.
TEST(XWingSealer, LogEnforcesItsOwnBound) {
    struct Greedy final : ISealer {
        int closed = 0;
        SealedRecord seal(const Bytes&, const Bytes&) override { return {Bytes(8, 1)}; }
        SealResult sealNext(const Bytes&, const Bytes&, std::size_t) override {
            return {SealResult::Status::Ok, {SealedRecord{Bytes(8, 1)}, SealedRecord{Bytes(8, 2)}}};
        }
        void closeSegment() override { ++closed; }
    } greedy;
    SealedLog log{greedy, {}, 24};
    EXPECT_EQ(log.append({}), SealedLog::Append::Ok);
    const Bytes before = log.exportBlob();
    EXPECT_EQ(before.size(), 24u);
    EXPECT_EQ(log.append({}), SealedLog::Append::Full);
    EXPECT_EQ(log.exportBlob(), before);
    EXPECT_EQ(log.count(), 1u);
    EXPECT_EQ(greedy.closed, 1);
}

TEST(XWingSealer, DefaultBoundHolds) {
    Rig r;
    auto status = SealedLog::Append::Ok;
    for (int i = 0; i < 100 && status == SealedLog::Append::Ok; ++i)
        status = r.log.append(Bytes(4096, 7));
    EXPECT_EQ(status, SealedLog::Append::Full);
    EXPECT_LE(r.log.exportBlob().size(), SealedLog::kDefaultMaxBytes);
    EXPECT_GT(r.log.exportBlob().size(), SealedLog::kDefaultMaxBytes - 2 * 4200);
}

TEST(XWingSealer, AStandaloneRecordIsRefused) {
    const XWingOwner owner(filled(0x44));
    SeededEntropy e{1};
    XWingSealer s{e};
    EXPECT_TRUE(s.seal(owner.publicKey(), bytes("x")).blob.empty());
}

TEST(XWingSealer, AChangedOwnerKeyOpensANewSegment) {
    const XWingOwner a(filled(0x44)), b(filled(0x45));
    SeededEntropy e{1};
    XWingSealer s{e};
    const auto first = s.sealNext(a.publicKey(), bytes("for a"), 100000);
    const auto second = s.sealNext(b.publicKey(), bytes("for b"), 100000);
    ASSERT_EQ(first.entries.size(), 2u);
    ASSERT_EQ(second.entries.size(), 2u);  // a header of its own, not a record under a's key
    const Bytes header = second.entries[0].blob;
    EXPECT_EQ(openRecord(segmentKey(b, header), header, 0, second.entries[1].blob), bytes("for b"));
    EXPECT_FALSE(openRecord(segmentKey(a, header), header, 0, second.entries[1].blob));
}

TEST(XWingSealer, SegmentKeyIsWipedWhenTheSegmentCloses) {
    const XWingOwner owner(filled(0x44));
    SeededEntropy e{1};
    alignas(XWingSealer) unsigned char mem[sizeof(XWingSealer)];
    const auto holds = [&](const Key32& k) {
        return std::search(mem, mem + sizeof mem, k.begin(), k.end()) != mem + sizeof mem;
    };
    auto* s = new (mem) XWingSealer(e);
    const auto keyOf = [&](const SealResult& r) {
        return r.entries.empty() ? filled(1) : segmentKey(owner, r.entries[0].blob);
    };

    const Key32 k1 = keyOf(s->sealNext(owner.publicKey(), bytes("x"), 100000));
    ASSERT_TRUE(holds(k1));  // proves the scan can find it
    s->closeSegment();
    EXPECT_FALSE(holds(k1));

    const Key32 k2 = keyOf(s->sealNext(owner.publicKey(), bytes("x"), 100000));
    EXPECT_TRUE(holds(k2));
    for (uint32_t i = 1; i < kMaxRecords; ++i)
        ASSERT_EQ(s->sealNext(owner.publicKey(), bytes("x"), 100000).entries.size(), 1u);
    EXPECT_FALSE(holds(k2));  // wiped with the last record, not with the next one

    const Key32 k3 = keyOf(s->sealNext(owner.publicKey(), bytes("x"), 100000));
    EXPECT_TRUE(holds(k3));
    s->~XWingSealer();
    EXPECT_FALSE(holds(k3));
}

TEST(SealerForOwnerKey, LengthChoosesTheProfile) {
    SeededEntropy e{1};
    const XWingOwner owner(filled(0x44));
    const Key32 x = totem::fixtures::ownerPublic();
    const Bytes x25519(x.begin(), x.end());

    auto classical = sealerForOwnerKey(x25519, e);
    const auto c = classical->sealNext(x25519, bytes("x"), 100000);
    ASSERT_EQ(c.entries.size(), 1u);
    EXPECT_EQ(c.entries[0].blob[0], 0x01);

    auto hybrid = sealerForOwnerKey(owner.publicKey(), e);
    const auto h = hybrid->sealNext(owner.publicKey(), bytes("x"), 100000);
    ASSERT_EQ(h.entries.size(), 2u);
    EXPECT_EQ(h.entries[0].blob[0], 0x02);
    EXPECT_EQ(h.entries[1].blob[0], 0x02);

    for (std::size_t n : {0u, 31u, 33u, 64u, 1184u, 1215u, 1217u, 1248u}) {
        const Bytes key(n, 9);
        const auto r = sealerForOwnerKey(key, e)->sealNext(key, bytes("x"), 100000);
        EXPECT_EQ(r.status, SealResult::Status::Failed) << n;
        EXPECT_TRUE(r.entries.empty()) << n;
    }
    // A hybrid key must never be truncated into a classical one.
    EXPECT_TRUE(RealSealer(e).seal(owner.publicKey(), bytes("x")).blob.empty());
}
