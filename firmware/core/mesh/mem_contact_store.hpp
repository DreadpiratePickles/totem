#pragma once

#include <map>

#include "core/mesh/contact_store.hpp"

namespace totem::mesh {

// In-memory IContactStore keyed by PeerId (list() is therefore ordered by PeerId).
class MemContactStore : public IContactStore {
public:
    AddResult add(const Contact& c) override;
    const Contact* get(const PeerId& id) const override;
    std::vector<Contact> list() const override;
    void setTrust(const PeerId& id, Trust t) override;
    void bind(const Contact& c) override;

private:
    std::map<PeerId, Contact> contacts_;
};

}  // namespace totem::mesh
