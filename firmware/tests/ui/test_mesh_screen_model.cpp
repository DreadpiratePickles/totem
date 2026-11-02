// Model-binding test for totem::ui::MeshScreenModel. TDD anchor for Task 11: onEvent
// folds the mesh.contact / mesh.message bus events (the EXACT ferrum::Value::Map shapes
// MeshService emits -- see core/services/mesh_service.hpp) into per-peer conversation
// rows. No LVGL / no display here: the model is pure data (keeps totem_tests LVGL-free).
#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

#include "core/bus/bus.hpp"
#include "core/mesh/contact.hpp"
#include "core/mesh/identity.hpp"
#include "core/mesh/message.hpp"
#include "core/ui/mesh_screen_model.hpp"

namespace {

// Peer id as the Bytes value MeshService uses: a 6-byte ferrum::Value::Bytes.
ferrum::Value peerValue(const totem::mesh::PeerId& p) {
    return ferrum::Value(ferrum::Value::Bytes(p.begin(), p.end()));
}

// mesh.contact payload, byte-for-byte the Map MeshService::publishContact_ emits.
ferrum::Event contactEvent(const totem::mesh::PeerId& p, const std::string& name,
                           totem::mesh::Trust trust) {
    return ferrum::Event{"mesh.contact",
                         ferrum::Value(ferrum::Value::Map{
                             {"peer", peerValue(p)},
                             {"name", ferrum::Value(name)},
                             {"trust", ferrum::Value(static_cast<int64_t>(trust))}})};
}

// mesh.message payload, byte-for-byte the Map MeshService emits on store.
ferrum::Event messageEvent(const totem::mesh::PeerId& p, const std::string& body,
                           totem::mesh::Dir dir, totem::mesh::Delivery delivery) {
    return ferrum::Event{"mesh.message",
                         ferrum::Value(ferrum::Value::Map{
                             {"peer", peerValue(p)},
                             {"body", ferrum::Value(body)},
                             {"dir", ferrum::Value(static_cast<int64_t>(dir))},
                             {"delivery", ferrum::Value(static_cast<int64_t>(delivery))}})};
}

}  // namespace

TEST(MeshScreenModel, BuildsRowsFromBusEvents) {
    ferrum::Bus bus;
    totem::ui::MeshScreenModel m;
    bus.subscribe("mesh.contact", [&](const ferrum::Event& e) { m.onEvent(e); });
    bus.subscribe("mesh.message", [&](const ferrum::Event& e) { m.onEvent(e); });

    totem::mesh::PeerId a{{0xA, 0xA, 0xA, 0xA, 0xA, 0xA}};
    // A contact first seen over the air (Unverified), then an inbound text from it.
    bus.publish(contactEvent(a, "node-aaa", totem::mesh::Trust::Unverified));
    bus.publish(messageEvent(a, "hi", totem::mesh::Dir::In, totem::mesh::Delivery::Acked));

    ASSERT_EQ(m.rows().size(), 1u);
    EXPECT_EQ(m.rows()[0].name, "node-aaa");
    EXPECT_EQ(m.rows()[0].lastBody, "hi");
    EXPECT_FALSE(m.rows()[0].verified);
    EXPECT_GE(m.rows()[0].unread, 1);
}

TEST(MeshScreenModel, TracksVerifiedUnreadAndLastBodyPerPeer) {
    totem::ui::MeshScreenModel m;
    totem::mesh::PeerId a{{1, 1, 1, 1, 1, 1}}, b{{2, 2, 2, 2, 2, 2}};

    // Two inbound messages from A raise its unread count; lastBody is the most recent.
    m.onEvent(contactEvent(a, "Ada", totem::mesh::Trust::Unverified));
    m.onEvent(messageEvent(a, "first", totem::mesh::Dir::In, totem::mesh::Delivery::Acked));
    m.onEvent(messageEvent(a, "second", totem::mesh::Dir::In, totem::mesh::Delivery::Acked));
    // A verifying contact event (tap-to-trust) flips the verified flag without adding a row.
    m.onEvent(contactEvent(a, "Ada", totem::mesh::Trust::Verified));

    // A distinct peer B gets its own row; an OUTBOUND message does not count as unread.
    m.onEvent(messageEvent(b, "yo", totem::mesh::Dir::Out, totem::mesh::Delivery::Sent));

    ASSERT_EQ(m.rows().size(), 2u);
    const totem::ui::ConvRow& ra = m.rows()[0];
    EXPECT_EQ(ra.name, "Ada");
    EXPECT_EQ(ra.lastBody, "second");
    EXPECT_TRUE(ra.verified);
    EXPECT_EQ(ra.unread, 2);

    const totem::ui::ConvRow& rb = m.rows()[1];
    EXPECT_EQ(rb.lastBody, "yo");
    EXPECT_EQ(rb.unread, 0);
    EXPECT_FALSE(rb.verified);
}
