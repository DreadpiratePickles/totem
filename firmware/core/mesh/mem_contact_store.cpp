#include "core/mesh/mem_contact_store.hpp"

namespace totem::mesh {

void MemContactStore::add(const Contact& c) {
    auto [it, inserted] = contacts_.try_emplace(c.id, c);
    if (inserted) return;
    // Existing contact: refresh the name, keep the HIGHER trust. Never downgrade
    // Verified -> Unverified here (an over-the-air re-sighting must not erase a user
    // verification); only setTrust() may do that. Upgrade Unverified -> Verified is allowed.
    Contact& cur = it->second;
    cur.name = c.name;
    if (c.trust == Trust::Verified) cur.trust = Trust::Verified;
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
