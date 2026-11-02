#include "core/ui/mesh_screen_model.hpp"

#include <cstddef>

#include "core/mesh/contact.hpp"  // mesh::Trust
#include "core/mesh/message.hpp"  // mesh::Dir

namespace totem::ui {

namespace {

// A valid peer field is a 6-byte Bytes value. Returns nullptr otherwise.
const ferrum::Value::Bytes* peerBytes(const ferrum::Event& e) {
    if (!e.data.is<ferrum::Value::Map>()) return nullptr;
    const ferrum::Value* p = e.data.get("peer");
    if (!p || !p->is<ferrum::Value::Bytes>()) return nullptr;
    const auto& b = p->as<ferrum::Value::Bytes>();
    if (b.size() != 6) return nullptr;
    return &b;
}

}  // namespace

ConvRow& MeshScreenModel::rowFor_(const Key& peer) {
    for (std::size_t i = 0; i < keys_.size(); ++i) {
        if (keys_[i] == peer) return rows_[i];
    }
    keys_.push_back(peer);
    rows_.emplace_back();
    return rows_.back();
}

void MeshScreenModel::onEvent(const ferrum::Event& e) {
    const ferrum::Value::Bytes* peer = peerBytes(e);
    if (!peer) return;  // non-map, missing/invalid peer -> ignore

    if (e.topic == "mesh.contact") {
        ConvRow& row = rowFor_(*peer);
        if (const ferrum::Value* name = e.data.get("name"); name && name->is<std::string>())
            row.name = name->as<std::string>();
        if (const ferrum::Value* trust = e.data.get("trust"); trust && trust->is<int64_t>())
            row.verified = trust->as<int64_t>() == static_cast<int64_t>(mesh::Trust::Verified);
    } else if (e.topic == "mesh.message") {
        ConvRow& row = rowFor_(*peer);
        if (const ferrum::Value* body = e.data.get("body"); body && body->is<std::string>())
            row.lastBody = body->as<std::string>();
        if (const ferrum::Value* dir = e.data.get("dir"); dir && dir->is<int64_t>() &&
            dir->as<int64_t>() == static_cast<int64_t>(mesh::Dir::In))
            row.unread++;
    }
    // Any other topic leaves the model unchanged.
}

}  // namespace totem::ui
