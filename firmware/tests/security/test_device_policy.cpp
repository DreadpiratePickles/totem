#include <gtest/gtest.h>

#include "core/crypto/primitives.hpp"
#include "core/mesh/wire.hpp"
#include "core/security/device_policy.hpp"

using namespace totem::security;
namespace crypto = totem::crypto;

TEST(SecureBoot, ReleaseRequiresV2AndClosedDebug) {
    SecureBootConfig c;
    EXPECT_EQ(checkSecureBoot(c, false), BootProblem::Ok);
    EXPECT_EQ(checkSecureBoot(c, true), BootProblem::NotV2);
    c.v2 = true;
    EXPECT_EQ(checkSecureBoot(c, true), BootProblem::JtagEnabled);
    c.jtagDisabled = true;
    EXPECT_EQ(checkSecureBoot(c, true), BootProblem::UartDownloadEnabled);
    c.uartDownloadDisabled = true;
    EXPECT_EQ(checkSecureBoot(c, true), BootProblem::KeyDigestMissing);
    c.keyDigestProgrammed = true;
    EXPECT_EQ(checkSecureBoot(c, true), BootProblem::Ok);
}

TEST(FlashEnc, ReleaseRejectsDevelopmentMode) {
    FlashEncConfig c;
    EXPECT_EQ(checkFlashEnc(c, false), FlashProblem::Ok);
    EXPECT_EQ(checkFlashEnc(c, true), FlashProblem::OffInRelease);
    c.mode = FlashMode::Development;
    EXPECT_EQ(checkFlashEnc(c, true), FlashProblem::DevelopmentInRelease);
    c.mode = FlashMode::Release;
    EXPECT_EQ(checkFlashEnc(c, true), FlashProblem::UartRomStillEnabled);
    c.uartRomDownloadDisabled = true;
    EXPECT_EQ(checkFlashEnc(c, true), FlashProblem::Ok);
}

TEST(MeshKey, ReleaseRequiresALinkKey) {
    EXPECT_TRUE(releaseMeshKeyOk(false, false));
    EXPECT_FALSE(releaseMeshKeyOk(false, true));
    EXPECT_TRUE(releaseMeshKeyOk(true, true));
}

TEST(Ota, SignatureAndRollback) {
    crypto::Key32 seed{};
    seed[0] = 7;
    const crypto::Key32 pub = crypto::ed25519PublicKey(seed);
    OtaImage image;
    image.version = 3;
    image.payload = {1, 2, 3, 4};
    const auto bytes = signOta(image, seed);
    EXPECT_EQ(verifyOta(bytes, pub, 2), OtaProblem::Ok);
    EXPECT_EQ(verifyOta(bytes, pub, 3), OtaProblem::Rollback);
    EXPECT_EQ(verifyOta(bytes, pub, 9), OtaProblem::Rollback);

    auto tampered = bytes;
    tampered[12] ^= 0xFF;
    EXPECT_EQ(verifyOta(tampered, pub, 0), OtaProblem::BadSignature);

    crypto::Key32 other = seed;
    other[1] = 9;
    EXPECT_EQ(verifyOta(bytes, crypto::ed25519PublicKey(other), 0), OtaProblem::BadSignature);
    EXPECT_EQ(verifyOta({1, 2, 3}, pub, 0), OtaProblem::Truncated);
}

TEST(MeshWire, SecureRoundTripRejectsWrongKeyAndTamper) {
    totem::mesh::Frame f;
    f.version = totem::mesh::kCurrentVersion;
    f.type = totem::mesh::FrameType::Text;
    f.id = 42;
    f.from = {1, 1, 1, 1, 1, 1};
    f.to = {2, 2, 2, 2, 2, 2};
    f.ts = 9;
    f.body = "ridge";
    crypto::Key32 key{};
    key[0] = 4;
    crypto::Nonce24 nonce{};
    nonce[0] = 1;
    const auto bytes = totem::mesh::encodeSecure(f, key, nonce);
    ASSERT_FALSE(bytes.empty());
    EXPECT_EQ(bytes[0], totem::mesh::kSecureVersion);
    auto got = totem::mesh::decodeSecure(bytes, key);
    ASSERT_TRUE(got);
    EXPECT_EQ(got->body, f.body);
    EXPECT_EQ(got->id, f.id);

    crypto::Key32 wrong = key;
    wrong[3] = 1;
    EXPECT_FALSE(totem::mesh::decodeSecure(bytes, wrong));

    auto tampered = bytes;
    tampered.back() ^= 0x01;
    EXPECT_FALSE(totem::mesh::decodeSecure(tampered, key));
    // A secure frame is not a v1 frame.
    EXPECT_FALSE(totem::mesh::decode(bytes));
}
