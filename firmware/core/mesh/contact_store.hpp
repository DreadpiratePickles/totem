#pragma once

#include <vector>

#include "core/mesh/contact.hpp"

namespace totem::mesh {

// Outcome of add(): a brand-new contact, a merge into an existing one, a key conflict (a known
// id presented a DIFFERENT established public key -- a hash collision or an attacker rebinding), or
// Rejected (the store is at its contact cap and holds no evictable unverified entry -- so an
// inbound-frame flood of rotating sender ids cannot grow the contact map without bound).
enum class AddResult { Inserted, Updated, KeyConflict, Rejected };

// Contact persistence boundary. Implementations MUST NOT downgrade trust in add():
// a Verified contact re-sighted as Unverified stays Verified. Only setTrust() changes
// trust explicitly, in either direction.
//
// TOFU key binding: the first non-placeholder public key seen for an id is authoritative. A later
// add() carrying a DIFFERENT established key for that id is a KeyConflict -- the stored contact is
// left UNCHANGED (key, name and trust) and the caller should alert the user. Only bind() (the
// user-confirmed NFC ceremony) may rebind an established key.
struct IContactStore {
    // Insert, or merge into an existing contact with the same PeerId and SAME key (name updated,
    // higher trust kept). Binds a first real key onto a placeholder entry. Returns KeyConflict and
    // changes nothing when an established key would be rebound. The return value may be ignored.
    virtual AddResult add(const Contact& c) = 0;
    // nullptr if unknown. The pointer is invalidated by the next mutating call.
    virtual const Contact* get(const PeerId& id) const = 0;
    virtual std::vector<Contact> list() const = 0;
    // Explicit trust change (either direction). No-op for an unknown PeerId.
    virtual void setTrust(const PeerId& id, Trust t) = 0;
    // Authoritative upsert for a user-confirmed contact (tap-to-trust): inserts, or OVERWRITES
    // pub, name and trust of the existing entry with the same PeerId. Unlike add() it may rebind
    // a stored pub and may carry Verified. Only the NFC-card ceremony should call this; the
    // caller guarantees c.id == peerIdOf(c.pub).
    virtual void bind(const Contact& c) = 0;
    virtual ~IContactStore() = default;
};

}  // namespace totem::mesh
