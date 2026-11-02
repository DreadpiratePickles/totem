#pragma once

// totem::mesh contact card - the NFC tap-to-trust payload, as a single NDEF record.
//
// The card is one NDEF *external-type* record (TNF 0x04), type "totem.dev:contact", in the
// short-record form. Fields are packed byte by byte - never by reinterpreting structs - so the
// layout is identical on the host and the device.
//
//   offset size field
//        0    1 header       0xD4 = MB | ME | SR | TNF=0x04 (single short external record)
//        1    1 type_len     17 (length of "totem.dev:contact")
//        2    1 payload_len  u8, = 40 + name_len
//        3   17 type         "totem.dev:contact" (ASCII)
//       20    1 version      (must equal kCardVersion)
//       21   32 pub          (PublicKey)
//       53    6 id           (PeerId; must equal peerIdOf(pub))
//       59    1 name_len     (<= kMaxCardName)
//       60  len name         (raw bytes)
//
// The message must be exactly one such record: trailing bytes, chunked / long-form /
// id-length records, other TNFs and other types are all rejected. The caller passes the NDEF
// message bytes only (no TLV wrapper or tag padding).

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/mesh/contact.hpp"
#include "core/mesh/identity.hpp"

namespace totem::mesh {

constexpr uint8_t kCardVersion = 1;

// payload_len is a single byte in a short record: 1 + 32 + 6 + 1 fixed bytes leave 215 for the name.
constexpr size_t kMaxCardName = 215;

// Returns the NDEF message bytes, or an empty vector if `name` exceeds kMaxCardName.
std::vector<uint8_t> encodeCard(const PublicKey& pub, const PeerId& id, const std::string& name);

// Parses a card. Returns nullopt (never throws, never reads out of bounds) on any malformed
// input: short buffer, wrong header/type/version, inconsistent lengths, trailing bytes, or an
// embedded id that does not equal peerIdOf(pub). The Contact is always Trust::Unverified.
std::optional<Contact> decodeCard(const std::vector<uint8_t>& bytes);

}  // namespace totem::mesh
