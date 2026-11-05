#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "core/crypto/primitives.hpp"
#include "core/security/sealed_log.hpp"
#include "core/security/sealer.hpp"
#include "core/security/sim_sealer.hpp"

using totem::security::ISealer;
using totem::security::SealedLog;
using totem::security::SealedRecord;
using totem::security::SimSealer;

namespace {
const std::vector<uint8_t> kPub = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
std::vector<uint8_t> bytes(const char* s) {
    std::vector<uint8_t> v;
    for (; *s; ++s) v.push_back(static_cast<uint8_t>(*s));
    return v;
}
bool contains(const std::vector<uint8_t>& hay, const std::vector<uint8_t>& needle) {
    return std::search(hay.begin(), hay.end(), needle.begin(), needle.end()) != hay.end();
}

// API-surface guards: the log and the sealer must expose NO way back to plaintext.
template <class T>
concept HasOpen = requires(T& t, std::vector<uint8_t> v) { t.open(v); };
template <class T>
concept HasDecrypt = requires(T& t, std::vector<uint8_t> v) { t.decrypt(v); };
template <class T>
concept HasUnseal = requires(T& t, std::vector<uint8_t> v) { t.unseal(v); };
template <class T>
concept HasPlaintext = requires(T& t) { t.plaintext(); };
template <class T>
concept HasRead = requires(T& t) { t.read(0); };
template <class T>
concept HasAt = requires(T& t) { t.at(0); };

std::array<uint8_t, 32> first32h(const totem::crypto::Hash64& h) {
    std::array<uint8_t, 32> o{};
    for (int i = 0; i < 32; ++i) o[i] = h[i];
    return o;
}

totem::crypto::Key32 deviceSeed() {
    totem::crypto::Key32 s{};
    s.fill(0x07);
    return s;
}

// Off-device verification: recompute the chain and check the Ed25519 signature with the
// device's PUBLIC key. Returns false on any tamper / reorder / truncation.
bool verifySignedLog(const std::vector<uint8_t>& blob, const totem::crypto::Key32& devicePub) {
    if (blob.size() < 8) return false;
    if (!(blob[0] == 'T' && blob[1] == 'S' && blob[2] == 'L' && blob[3] == '1')) return false;
    const uint32_t count = static_cast<uint32_t>(blob[4]) | (static_cast<uint32_t>(blob[5]) << 8) |
                           (static_cast<uint32_t>(blob[6]) << 16) |
                           (static_cast<uint32_t>(blob[7]) << 24);
    size_t off = 8;
    std::array<uint8_t, 32> chain = first32h(totem::crypto::blake2b(bytes("TOTEM-sealed-log/v1")));
    for (uint32_t i = 0; i < count; ++i) {
        if (off + 4 > blob.size()) return false;
        const uint32_t len = static_cast<uint32_t>(blob[off]) |
                             (static_cast<uint32_t>(blob[off + 1]) << 8) |
                             (static_cast<uint32_t>(blob[off + 2]) << 16) |
                             (static_cast<uint32_t>(blob[off + 3]) << 24);
        off += 4;
        if (off + len > blob.size()) return false;
        std::vector<uint8_t> rec(blob.begin() + off, blob.begin() + off + len);
        off += len;
        std::vector<uint8_t> in(chain.begin(), chain.end());
        in.insert(in.end(), rec.begin(), rec.end());
        chain = first32h(totem::crypto::blake2b(in));
    }
    if (off + 32 + 64 != blob.size()) return false;
    std::array<uint8_t, 32> head{};
    for (int i = 0; i < 32; ++i) head[i] = blob[off + i];
    if (head != chain) return false;
    totem::crypto::Sig64 sig{};
    for (int i = 0; i < 64; ++i) sig[i] = blob[off + 32 + i];
    std::vector<uint8_t> signedRegion(blob.begin(), blob.begin() + 8);
    signedRegion.insert(signedRegion.end(), head.begin(), head.end());
    return totem::crypto::ed25519Check(devicePub, sig, signedRegion);
}
}  // namespace

TEST(SealedLog, AppendIncrementsCount) {
    SimSealer s;
    SealedLog log(s, kPub);
    EXPECT_EQ(log.count(), 0u);
    log.append(bytes("a"));
    EXPECT_EQ(log.count(), 1u);
    log.append(bytes("bb"));
    EXPECT_EQ(log.count(), 2u);
}

TEST(SealedLog, ExportGrowsWithAppends) {
    SimSealer s;
    SealedLog log(s, kPub);
    size_t prev = log.exportBlob().size();
    EXPECT_EQ(prev, 0u);
    for (int i = 0; i < 3; ++i) {
        log.append(bytes("telemetry-sample"));
        size_t now = log.exportBlob().size();
        EXPECT_GT(now, prev);
        prev = now;
    }
}

TEST(SealedLog, NoPlaintextRetained) {
    SimSealer s;
    SealedLog log(s, kPub);
    const auto secret = bytes("DISTINCTIVE-HEART-RATE-72bpm");
    log.append(secret);
    const auto blob = log.exportBlob();
    EXPECT_FALSE(blob.empty());
    // NOTE: this only shows the NON-CRYPTO stand-in obscures the bytes; it does NOT
    // demonstrate security. Real confidentiality comes from the age/X25519 sealer.
    EXPECT_FALSE(contains(blob, secret));
}

TEST(SealedLog, NoDecryptOrPlaintextAccessor) {
    static_assert(!HasOpen<SealedLog>);
    static_assert(!HasDecrypt<SealedLog>);
    static_assert(!HasUnseal<SealedLog>);
    static_assert(!HasPlaintext<SealedLog>);
    static_assert(!HasRead<SealedLog>);
    static_assert(!HasAt<SealedLog>);
    static_assert(!HasOpen<ISealer>);
    static_assert(!HasDecrypt<ISealer>);
    static_assert(!HasUnseal<ISealer>);
    static_assert(!HasOpen<SimSealer>);
    static_assert(!HasDecrypt<SimSealer>);
    SUCCEED();
}

TEST(SealedLog, SealedRecordIsOpaqueAndDifferentFromPlaintext) {
    SimSealer s;
    const auto pt = bytes("hello");
    SealedRecord r = s.seal(kPub, pt);
    EXPECT_GT(r.blob.size(), pt.size());  // framed (length prefix)
    EXPECT_NE(r.blob, pt);
}

TEST(SealedLog, ExportFramingIsLengthPrefixed) {
    SimSealer s;
    SealedLog log(s, kPub);
    log.append(bytes("one"));
    log.append(bytes("three"));
    const auto blob = log.exportBlob();
    // Walk u32-LE length-prefixed frames; must consume the blob exactly, 2 frames.
    size_t off = 0, frames = 0;
    while (off + 4 <= blob.size()) {
        uint32_t len = static_cast<uint32_t>(blob[off]) |
                       (static_cast<uint32_t>(blob[off + 1]) << 8) |
                       (static_cast<uint32_t>(blob[off + 2]) << 16) |
                       (static_cast<uint32_t>(blob[off + 3]) << 24);
        off += 4 + len;
        ++frames;
    }
    EXPECT_EQ(off, blob.size());
    EXPECT_EQ(frames, 2u);
}

TEST(SealedLog, EmptyKeyStillObscures) {
    SimSealer s;
    SealedLog log(s, {});
    const auto secret = bytes("DISTINCTIVE-PAYLOAD");
    log.append(secret);
    EXPECT_FALSE(contains(log.exportBlob(), secret));
}

TEST(SealedLog, SignedExportVerifies) {
    SimSealer s;
    SealedLog log(s, kPub);
    log.append(bytes("r0"));
    log.append(bytes("r1"));
    log.append(bytes("r2"));
    const auto devPub = totem::crypto::ed25519PublicKey(deviceSeed());
    EXPECT_TRUE(verifySignedLog(log.exportSignedBlob(deviceSeed()), devPub));
}

TEST(SealedLog, SignedExportDetectsRecordTamper) {
    SimSealer s;
    SealedLog log(s, kPub);
    log.append(bytes("r0"));
    log.append(bytes("r1"));
    const auto devPub = totem::crypto::ed25519PublicKey(deviceSeed());
    auto blob = log.exportSignedBlob(deviceSeed());
    blob[12] ^= 0x01;  // flip a byte inside the first sealed record -> chain mismatch
    EXPECT_FALSE(verifySignedLog(blob, devPub));
}

TEST(SealedLog, SignedExportDetectsCountTamper) {
    SimSealer s;
    SealedLog log(s, kPub);
    log.append(bytes("r0"));
    log.append(bytes("r1"));
    const auto devPub = totem::crypto::ed25519PublicKey(deviceSeed());
    auto blob = log.exportSignedBlob(deviceSeed());
    blob[4] ^= 0x01;  // flip the record count (truncation/extension protection)
    EXPECT_FALSE(verifySignedLog(blob, devPub));
}

TEST(SealedLog, SignedExportDetectsChainHeadTamper) {
    SimSealer s;
    SealedLog log(s, kPub);
    log.append(bytes("r0"));
    log.append(bytes("r1"));
    const auto devPub = totem::crypto::ed25519PublicKey(deviceSeed());
    auto blob = log.exportSignedBlob(deviceSeed());
    blob[blob.size() - 80] ^= 0x01;  // flip a byte in chainHead (sits before the 64-byte sig)
    EXPECT_FALSE(verifySignedLog(blob, devPub));
}

TEST(SealedLog, SignedExportRejectsWrongDeviceKey) {
    SimSealer s;
    SealedLog log(s, kPub);
    log.append(bytes("r0"));
    const auto blob = log.exportSignedBlob(deviceSeed());
    totem::crypto::Key32 otherSeed{};
    otherSeed.fill(0x55);
    EXPECT_FALSE(verifySignedLog(blob, totem::crypto::ed25519PublicKey(otherSeed)));
}
