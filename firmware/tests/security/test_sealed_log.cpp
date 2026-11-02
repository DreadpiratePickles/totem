#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <vector>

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
