#pragma once
// Mesh conversation-list presentation model. Pure data + bus binding -- NO LVGL here (so
// the unit test links without a display, preserving the Phase-0 boundary). MeshScreenLvgl
// renders the rows; this type only decides WHAT to show, never how to draw it.
//
// Binding (MeshScreenModel::onEvent) -- it consumes the EXACT ferrum::Value::Map payloads
// MeshService publishes (see core/services/mesh_service.hpp), keyed by the 6-byte peer id:
//
//   topic "mesh.contact"  { "peer":  Bytes[6],
//                           "name":  string,
//                           "trust": int64 (mesh::Trust; 0 = Unverified, 1 = Verified) }
//       -> upserts the peer's row: sets name, and verified = (trust == Verified).
//
//   topic "mesh.message"  { "peer":     Bytes[6],
//                           "body":     string,
//                           "dir":      int64 (mesh::Dir; 0 = In, 1 = Out),
//                           "delivery": int64 (mesh::Delivery) }
//       -> upserts the peer's row: lastBody = body; an inbound (dir == In) message
//          increments unread.
//
// Rows are kept in first-seen order. Unknown topics, non-map payloads, a peer that is not
// Bytes[6], and type mismatches are ignored, leaving the model unchanged.
#include <cstdint>
#include <string>
#include <vector>

#include "core/bus/event.hpp"

namespace totem::ui {

// One conversation, as plain values. The 6-byte peer key is held internally by the model.
struct ConvRow {
    std::string name;      // contact display name (empty until a mesh.contact arrives)
    std::string lastBody;  // most recent message body, either direction
    int unread = 0;        // count of inbound messages folded in
    bool verified = false; // true once a mesh.contact with trust == Verified is seen
};

// Subscribe MeshScreenModel::onEvent to "mesh.contact" + "mesh.message"; read rows() each frame.
class MeshScreenModel {
public:
    void onEvent(const ferrum::Event& e);
    const std::vector<ConvRow>& rows() const { return rows_; }

private:
    using Key = std::vector<uint8_t>;  // the 6-byte peer id
    // Returns the row for `peer`, creating it (in first-seen order) if new.
    ConvRow& rowFor_(const Key& peer);

    std::vector<Key> keys_;       // peer id per row, parallel to rows_ (first-seen order)
    std::vector<ConvRow> rows_;
};

}  // namespace totem::ui
