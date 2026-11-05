#include "core/mesh/mem_contact_store.hpp"

namespace totem::mesh {

namespace {
// All-zero public key = no real key bound yet (a routing-only / TOFU placeholder).
bool isPlaceholder(const PublicKey& p) {
    for (uint8_t b : p)
        if (b != 0) return false;
    return true;
}
}  // namespace

AddResult MemContactStore::add(const Contact& c) {
    auto it = contacts_.find(c.id);
    if (it == contacts_.end()) {
        contacts_.emplace(c.id, c);
        return AddResult::Inserted;
    }
    Contact& cur = it->second;
    const bool curHasKey = !isPlaceholder(cur.pub);
    const bool incHasKey = !isPlaceholder(c.pub);
    // An established key that a re-sighting would rebind is a conflict: change nothing, so a
    // hash collision or an attacker cannot poison a known contact's key, name or trust.
    if (curHasKey && incHasKey && cur.pub != c.pub) return AddResult::KeyConflict;
    // Bind a first real key onto a placeholder entry (TOFU: first key wins).
    if (!curHasKey && incHasKey) cur.pub = c.pub;
    // Same (or still-unknown) key: refresh the name, keep the HIGHER trust. Never downgrade
    // Verified -> Unverified here (an over-the-air re-sighting must not erase a user
    // verification); only setTrust() may do that.
    cur.name = c.name;
    if (c.trust == Trust::Verified) cur.trust = Trust::Verified;
    return AddResult::Updated;
}

const Contact* MemContactStore::get(const PeerId& id) const {
    auto it = contacts_.find(id);
    return it == contacts_.end() ? nullptr : &it->second;
}

std::vector<Contact> MemContactStore::list() const {
    std::vector<Contact> out;
    out.reserve(contacts_.size());
    for (const auto& [id, c] : contacts_) out.push_back(c);
    return out;
}

void MemContactStore::setTrust(const PeerId& id, Trust t) {
    auto it = contacts_.find(id);
    if (it != contacts_.end()) it->second.trust = t;
}

void MemContactStore::bind(const Contact& c) { contacts_.insert_or_assign(c.id, c); }

}  // namespace totem::mesh
