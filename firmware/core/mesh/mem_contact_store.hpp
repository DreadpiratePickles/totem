#pragma once

#include <cstddef>
#include <map>

#include "core/mesh/contact_store.hpp"

namespace totem::mesh {

// In-memory IContactStore keyed by PeerId (list() is therefore ordered by PeerId).
//
// Bounded: add() holds at most kMaxContacts. At the cap a new auto-add evicts one non-Verified
// (TOFU placeholder) entry to make room, so a flood of rotating sender ids churns within the bound
// instead of growing forever; Verified contacts are never evicted, and if every entry is Verified
// the add is Rejected. bind() (the user NFC ceremony) is not subject to the cap.
class MemContactStore : public IContactStore {
public:
    static constexpr size_t kMaxContacts = 256;

    AddResult add(const Contact& c) override;
    const Contact* get(const PeerId& id) const override;
    std::vector<Contact> list() const override;
    void setTrust(const PeerId& id, Trust t) override;
    void bind(const Contact& c) override;
    size_t size() const { return contacts_.size(); }

private:
    bool evictOneUnverified();  // erase one non-Verified entry; false if none exists

    std::map<PeerId, Contact> contacts_;
};

}  // namespace totem::mesh
