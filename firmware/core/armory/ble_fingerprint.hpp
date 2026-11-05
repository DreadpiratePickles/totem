#pragma once

// AD-structure fingerprint for BLE adverts from randomized (private) addresses.
//
// A device using a resolvable/non-resolvable random address rotates its MAC (often every ~15 min),
// so address-keyed tracking sees each rotation as a brand-new device. The *shape* of its
// advertising data, however, is far more stable than its address: the manufacturer company id, the
// set of service UUIDs it advertises, its local name, which optional AD fields it includes. Hashing
// those stable structural fields yields a value that tends to survive a MAC rotation, letting a
// survey correlate "these addresses are probably one device."
//
// IMPORTANT: this is a CORRELATION HEURISTIC, not a unique device identifier. Two different units of
// the same model advertise identically and collide; a single device can also change shape (e.g. when
// it starts/stops including a name). Deliberately address-independent and payload-content-independent
// (manufacturer-data *content* usually carries the rotating identifier, so only its length is mixed,
// never its bytes).

#include <cstdint>
#include <string>

#include "core/armory/observation.hpp"

namespace totem::armory {

// Stable 32-bit fingerprint of the advert's AD structure (FNV-1a over the fields described above).
// Independent of adv.addr and of manufacturer-data content.
uint32_t adStructureFingerprint(const BleAdv& adv);

// Short display tag for a fingerprint, e.g. 0xA1B2C3D4 -> "~a1b2c3d4". Lets the UI show which
// rotating rows share a shape.
std::string fingerprintTag(uint32_t fp);

}  // namespace totem::armory
