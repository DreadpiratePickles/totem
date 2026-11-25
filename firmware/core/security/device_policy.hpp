#pragma once

// Host-checkable policy for the ESP32-S3 release image. The device itself applies
// these with ESP-IDF (see firmware/security/sdkconfig.release). This header is what
// the tests pin, so a release config that leaves JTAG on or flash encryption in
// development mode fails here before anyone flashes it.
//
// Key provisioning (do this once, on a trusted machine, over the pogo dock):
//   1. Generate the secure-boot v2 signing key (RSA-3072) offline. The S3 ROM accepts no other scheme. The private
//      key never goes on the watch and never goes in the repo. Burn the public-key
//      digest into the secure-boot eFuse (one-time).
//   2. Generate the flash-encryption key on the device (ESP-IDF "release" mode
//      generates it in the eFuse block and then write-protects that block). Do not
//      export it. Development mode, which keeps the key readable, is not a release.
//   3. Generate the mesh link key (32 random bytes) and the OTA signing seed
//      (Ed25519, matching core/crypto on the host; the device secure-boot key is
//      the separate RSA key from step 1). Store the mesh key in an encrypted NVS
//      namespace. The OTA private seed stays on the signing machine.
//   4. Burn the anti-rollback eFuse app version to the version of the first
//      release image. Later images must have a strictly greater version.
//   5. Disable UART ROM download and JTAG (pad + USB) in the same eFuse write.
// A lost signing key means that device cannot take another signed update. There
// is no recovery image that skips secure boot.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/crypto/primitives.hpp"

namespace totem::security {

enum class BootProblem {
    Ok,
    NotV2,
    JtagEnabled,
    UartDownloadEnabled,
    KeyDigestMissing,
};

struct SecureBootConfig {
    bool v2 = false;
    bool jtagDisabled = false;
    bool uartDownloadDisabled = false;
    bool keyDigestProgrammed = false;
};

// `release` is true for a production image. A dev image may leave JTAG on.
inline BootProblem checkSecureBoot(const SecureBootConfig& c, bool release) {
    if (!release) return BootProblem::Ok;
    if (!c.v2) return BootProblem::NotV2;
    if (!c.jtagDisabled) return BootProblem::JtagEnabled;
    if (!c.uartDownloadDisabled) return BootProblem::UartDownloadEnabled;
    if (!c.keyDigestProgrammed) return BootProblem::KeyDigestMissing;
    return BootProblem::Ok;
}

enum class FlashMode { Off, Development, Release };

enum class FlashProblem { Ok, OffInRelease, DevelopmentInRelease, UartRomStillEnabled };

struct FlashEncConfig {
    FlashMode mode = FlashMode::Off;
    bool uartRomDownloadDisabled = false;
};

inline FlashProblem checkFlashEnc(const FlashEncConfig& c, bool release) {
    if (!release) return FlashProblem::Ok;
    if (c.mode == FlashMode::Off) return FlashProblem::OffInRelease;
    if (c.mode == FlashMode::Development) return FlashProblem::DevelopmentInRelease;
    if (!c.uartRomDownloadDisabled) return FlashProblem::UartRomStillEnabled;
    return FlashProblem::Ok;
}

// A release image with no mesh link key must not ship. Dev builds may run the
// plaintext v1 frames the host tests already cover.
inline bool releaseMeshKeyOk(bool hasLinkKey, bool release) {
    return !release || hasLinkKey;
}

// Signed OTA image. The host signer uses Ed25519 (core/crypto). The device
// secure-boot signature is the separate ESP-IDF secure-boot v2 signature; this
// image signature is the app-level rollback check on top of that.
//
// Layout, little-endian:
//   0  4  magic "TOTM"
//   4  4  version u32   (must be strictly greater than the burned anti-rollback)
//   8  4  payload length u32
//  12  n  payload
//  12+n 64 Ed25519 signature over the bytes before the signature
inline constexpr char kOtaMagic[4] = {'T', 'O', 'T', 'M'};

enum class OtaProblem { Ok, Truncated, BadMagic, BadSignature, Rollback };

struct OtaImage {
    uint32_t version = 0;
    std::vector<uint8_t> payload;
};

std::vector<uint8_t> signOta(const OtaImage& image, const crypto::Key32& seed);
OtaProblem verifyOta(const std::vector<uint8_t>& bytes, const crypto::Key32& pub, uint32_t minVersionExclusive);

}  // namespace totem::security
