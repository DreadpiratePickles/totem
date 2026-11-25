#pragma once

// totem::mesh wire frame - the on-the-wire encoding of a text message or its ack.
//
// On hardware this frame rides inside MeshCore's app payload (the exact envelope is
// decided at adapter time) and may later become canonical CBOR. The interface below
// (Frame / encode / decode) stays the same either way; only the byte layout changes.
//
// These bytes are not encrypted and not authenticated. MeshCore (or a later AEAD
// wrapper over core/crypto) has to provide that. Do not treat a decoded Frame as trusted.
//
// Current layout (fixed, little-endian, packed field by field - never by reinterpreting
// structs, so it is identical on the host and the device):
//
//   offset size field
//        0    1 version   (must equal kCurrentVersion)
//        1    1 type      (FrameType: 0 = Text, 1 = Ack)
//        2    8 id        (u64 LE)
//       10    6 from      (PeerId)
//       16    6 to        (PeerId)
//       22    8 ts        (u64 LE)
//       30    2 body_len  (u16 LE, <= kMaxBody)
//       32  len body      (raw bytes)

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/crypto/primitives.hpp"
#include "core/mesh/identity.hpp"
#include "core/mesh/message.hpp"

namespace totem::mesh {

enum class FrameType : uint8_t { Text = 0, Ack = 1 };

struct Frame {
    uint8_t version;
    FrameType type;
    MsgId id;
    PeerId from;
    PeerId to;
    uint64_t ts;
    std::string body;
};

inline constexpr size_t kMaxBody = 180;
inline constexpr uint8_t kCurrentVersion = 1;
// Version 2 is the same frame, sealed with XChaCha20-Poly1305 under the mesh
// link key. The nonce and mac travel in the clear; the v1 encoding is the
// ciphertext. The version byte is authenticated. A release image must send only version 2
// (see MeshService).
inline constexpr uint8_t kSecureVersion = 2;
// Version 3 (core/mesh/session.hpp) carries the v1 encoding inside a per-peer session.

// LoRa carries at most 255 bytes of payload. kMaxBody text must fit in either sealed form.
inline constexpr size_t kLoRaMaxPayload = 255;
inline constexpr size_t kFrameHeaderSize = 1 + 1 + 8 + 6 + 6 + 8 + 2;  // 32
inline constexpr size_t kSecureOverhead = 1 + 24 + 16;                 // 41
static_assert(kFrameHeaderSize + kMaxBody + kSecureOverhead <= kLoRaMaxPayload);  // 253

// Serialize. A body longer than kMaxBody yields an EMPTY vector (never truncates);
// callers treat empty as an error. The version byte written is f.version as given.
std::vector<uint8_t> encode(const Frame& f);

// Parse. Returns nullopt for: buffer shorter than the fixed header, version !=
// kCurrentVersion, unknown type, body_len > kMaxBody, or body_len exceeding the
// remaining bytes. Never throws and never reads out of bounds.
std::optional<Frame> decode(const std::vector<uint8_t>& bytes);

// Seal a frame. Empty on an oversize body. The caller supplies 24 fresh random bytes as the nonce:
// 192 bits is large enough that random nonces never repeat in practice, across reboots and across
// every node that shares the key. A counter would need persisting and per-node separation.
std::vector<uint8_t> encodeSecure(const Frame& f, const crypto::Key32& key, const crypto::Nonce24& nonce);

// nullopt on a bad version, a bad mac, a truncated buffer, or a v1 frame that
// does not decode. A wrong key is indistinguishable from a tampered frame.
std::optional<Frame> decodeSecure(const std::vector<uint8_t>& bytes, const crypto::Key32& key);

}  // namespace totem::mesh
