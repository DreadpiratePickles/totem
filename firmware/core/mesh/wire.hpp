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

// Serialize. A body longer than kMaxBody yields an EMPTY vector (never truncates);
// callers treat empty as an error. The version byte written is f.version as given.
std::vector<uint8_t> encode(const Frame& f);

// Parse. Returns nullopt for: buffer shorter than the fixed header, version !=
// kCurrentVersion, unknown type, body_len > kMaxBody, or body_len exceeding the
// remaining bytes. Never throws and never reads out of bounds.
std::optional<Frame> decode(const std::vector<uint8_t>& bytes);

}  // namespace totem::mesh
