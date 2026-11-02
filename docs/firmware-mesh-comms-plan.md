# TOTEM Mesh & Comms — Implementation Plan (simulator slice)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The messaging foundation of TOTEM's mesh — identity, contacts with a TOFU/verified trust model, a text/ack wire format, a delivery state machine, NFC tap-to-trust, and a `MeshService` on the Ferrum bus — all built and tested on the desktop simulator via a fake mesh adapter, with no radio.

**Architecture:** New `firmware/core/mesh/` units (identity, contact, message, stores, wire, contact-card, `IMeshStack`/`SimMeshAdapter`/`RadioArbiter`) plus `firmware/core/services/mesh_service.*`. `MeshService` turns Ferrum commands into sends and inbound packets into `mesh.*` bus events, driving everything through `SimMeshAdapter` so it is deterministic and host-testable. The real `MeshCoreAdapter` behind `IMeshStack` is a later hardware-phase plan, not this one.

**Tech Stack:** C++20, CMake, GoogleTest (host), building on the Phase 0 skeleton (`ferrum::Value`/`Bus`, `Service`/`ServiceContainer`, `totem::hal`, the LVGL/SDL sim). No new third-party dependency.

**Spec:** `docs/firmware-mesh-comms-spec.md`

## Global Constraints

- Language: **C++20**, host build, no ESP-IDF headers, **standard library only** (no new dependency). Applies to every task.
- Namespaces: mesh code in **`totem::mesh`**; the service in `totem` (like other services); reuse `ferrum::*` and `totem::hal::*` from Phase 0.
- **No real cryptography in this slice.** Keys are opaque fixed-size byte arrays; the sim uses **deterministic test keys**; `PeerId` derivation uses a documented **non-cryptographic** hash placeholder (replaced by a real hash + MeshCore's on-air crypto in the hardware phase). Trust (`Unverified`/`Verified`) models **provenance**, not cryptographic verification, in the sim.
- Types (pin these exactly; defined in Task 2, used verbatim after): `using PublicKey = std::array<uint8_t,32>;` `using PrivateKey = std::array<uint8_t,32>;` `using PeerId = std::array<uint8_t,6>;` (std::array gives `==`/`<` for map keys).
- A **received mesh frame may only ever produce data/events — never execute a Tier-2/Tier-3 command.** Enforced via the dispatch change in Task 1.
- No service calls another service directly — only via `ferrum::Bus`.
- Build/test entry: `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest --test-dir build --output-on-failure`. Every task keeps the whole suite green.
- Private key bytes must never appear in a bus event, a log, or a transmitted frame.

## Review Focus

- **Malformed inbound frame / contact card** (Tasks 5, 6, 8): a short, truncated, wrong-version, or wrong-type buffer must decode to a defined failure (`nullopt`/error), never throw past the decoder and never crash `MeshService`.
- **Over-long message body** (Tasks 5, 9): a body beyond the wire cap is rejected with the defined error and **nothing is transmitted** — never silently truncated.
- **Ack loop / amplification** (Task 8): an ack frame is never itself acked; inbound acks for an unknown `msg_id` are ignored; no inbound→ack→inbound loop.
- **Externally-sourced privileged command** (Task 1): a `Command` tagged `External` that names a Tier-2/Tier-3 action must be refused (not executed, not challenged into execution) regardless of the `tier` field it carries.
- **Trust downgrade / spoof** (Tasks 3, 10): a contact already `Verified` is never silently reverted to `Unverified` by a subsequent over-the-air (TOFU) sighting; only an explicit action changes trust.

---

### Task 1: Harden Ferrum dispatch (tier gate + source tag)

**Files:**
- Modify: `firmware/core/bus/command.hpp`, `firmware/core/bus/bus.hpp`, `firmware/core/bus/bus.cpp`
- Test: `firmware/tests/bus/test_bus_commands.cpp` (extend)

**Interfaces:**
- Consumes: Phase 0 `ferrum::Bus`, `Command`, `Tier`.
- Produces: `enum class ferrum::Source { Local, External };` added to `Command` as `Source source = Source::External;` (default **fail-closed** = least trusted). `dispatch` now: unknown action → 404; **effective tier = max(cmd.tier, registered required)**; if effective tier is `T3` → 202 (challenge); **if `cmd.source == External` and effective tier is `>= T2` → 403 (refused, handler not run)**; else run handler.

- [ ] **Step 1: Write the failing tests** (extend the existing file; keep the 3 original tests):

```cpp
TEST(BusCommands, EffectiveTierUsesRegisteredWhenCallerUnderclaims) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("sec.x", ferrum::Tier::T3,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0,std::monostate{}}; });
    auto r = bus.dispatch({"sec.x", std::monostate{}, ferrum::Tier::T0, 1, ferrum::Source::Local});
    EXPECT_EQ(r.code, 202);           // registered T3 wins over caller-claimed T0
    EXPECT_FALSE(ran);
}
TEST(BusCommands, ExternalSourceCannotRunPrivilegedAction) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("cfg.set", ferrum::Tier::T2,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0,std::monostate{}}; });
    auto r = bus.dispatch({"cfg.set", std::monostate{}, ferrum::Tier::T0, 1, ferrum::Source::External});
    EXPECT_EQ(r.code, 403);
    EXPECT_FALSE(ran);
}
TEST(BusCommands, LocalTier0StillRuns) {
    ferrum::Bus bus; bool ran=false;
    bus.registerHandler("ui.select", ferrum::Tier::T0,
        [&](const ferrum::Command&){ ran=true; return ferrum::CommandResult{0,std::monostate{}}; });
    EXPECT_EQ(bus.dispatch({"ui.select", std::monostate{}, ferrum::Tier::T0, 1, ferrum::Source::Local}).code, 0);
    EXPECT_TRUE(ran);
}
```

- [ ] **Step 2: Run; verify the new tests fail** — Run: `ctest --test-dir build -R BusCommands`. Expected: FAIL (Source unknown / new logic absent). The 3 original tests still compile (they brace-init without `source`, which now defaults to `External` — update them to pass `Source::Local` so their pre-existing semantics hold).
- [ ] **Step 3: Implement** `Source` (default `External`), add the `source` field to `Command` (keep `tier=Tier::T3`, `nonce=0` fail-closed defaults), and the new `dispatch` arbiter order (404 → effective tier → T3 challenge → External+≥T2 refuse → run). Add `403` to the documented code set. Update the 3 original tests to pass `Source::Local`.
- [ ] **Step 4: Run; verify all pass** — Run: `ctest --test-dir build -R BusCommands`, then the full suite. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(ferrum): effective-tier gate + source tag (fail-closed external)"`

---

### Task 2: Identity & PeerId

**Files:**
- Create: `firmware/core/mesh/identity.hpp`, `firmware/core/mesh/identity.cpp`
- Test: `firmware/tests/mesh/test_identity.cpp`

**Interfaces:**
- Produces: the key/id aliases (Global Constraints); `struct totem::mesh::Identity { PublicKey pub; PrivateKey priv; PeerId id; };`; `Identity Identity::deterministic(uint64_t seed);` (fills pub/priv from the seed deterministically, derives `id`); free function `PeerId peerIdOf(const PublicKey&);` (first 6 bytes of a documented non-crypto hash of the key).

- [ ] **Step 1: Write the failing tests**:

```cpp
TEST(Identity, DeterministicAndIdDerived) {
    auto a = totem::mesh::Identity::deterministic(1);
    auto b = totem::mesh::Identity::deterministic(1);
    EXPECT_EQ(a.pub, b.pub);                       // deterministic
    EXPECT_NE(totem::mesh::Identity::deterministic(2).pub, a.pub);
    EXPECT_EQ(a.id, totem::mesh::peerIdOf(a.pub));  // id derived from pub
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R Identity`. Expected: FAIL.
- [ ] **Step 3: Implement** the aliases, `Identity::deterministic` (a simple reproducible fill from the seed), and `peerIdOf` (a well-distributed non-crypto hash → first 6 bytes; comment that a real hash + crypto arrive in the hardware phase).
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R Identity`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): identity + PeerId derivation"`

---

### Task 3: Contact model + MemContactStore

**Files:**
- Create: `firmware/core/mesh/contact.hpp`, `firmware/core/mesh/contact_store.hpp`, `firmware/core/mesh/mem_contact_store.{hpp,cpp}`
- Test: `firmware/tests/mesh/test_contact_store.cpp`

**Interfaces:**
- Consumes: Task 2 types.
- Produces: `enum class totem::mesh::Trust { Unverified, Verified };`; `struct Contact { PublicKey pub; PeerId id; std::string name; Trust trust; };`; `struct IContactStore { virtual void add(const Contact&)=0; virtual const Contact* get(const PeerId&) const=0; virtual std::vector<Contact> list() const=0; virtual void setTrust(const PeerId&, Trust)=0; virtual ~IContactStore()=default; };`; `MemContactStore : IContactStore`. **`add` of an existing PeerId updates name but never downgrades `Verified`→`Unverified`.**

- [ ] **Step 1: Write the failing tests**:

```cpp
TEST(ContactStore, AddGetListAndNoTrustDowngrade) {
    totem::mesh::MemContactStore s;
    totem::mesh::Contact c{{}, {{1,2,3,4,5,6}}, "A", totem::mesh::Trust::Verified};
    s.add(c);
    ASSERT_NE(s.get(c.id), nullptr);
    EXPECT_EQ(s.get(c.id)->trust, totem::mesh::Trust::Verified);
    s.add({{}, c.id, "A-again", totem::mesh::Trust::Unverified});  // TOFU re-sight
    EXPECT_EQ(s.get(c.id)->trust, totem::mesh::Trust::Verified);   // not downgraded
    EXPECT_EQ(s.list().size(), 1u);
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R ContactStore`. Expected: FAIL.
- [ ] **Step 3: Implement** the model and `MemContactStore` (map keyed by `PeerId`; `add` merges, never downgrading trust; `setTrust` is the explicit path that may change trust either way).
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R ContactStore`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): contact model + in-memory store (no trust downgrade)"`

---

### Task 4: Message model + MemConversationStore

**Files:**
- Create: `firmware/core/mesh/message.hpp`, `firmware/core/mesh/conversation_store.hpp`, `firmware/core/mesh/mem_conversation_store.{hpp,cpp}`
- Test: `firmware/tests/mesh/test_conversation_store.cpp`

**Interfaces:**
- Consumes: Task 2 types.
- Produces: `enum class totem::mesh::Dir { In, Out };`; `enum class Delivery { Queued, Sent, Acked, Failed };`; `using MsgId = uint64_t;`; `struct Message { MsgId id; PeerId peer; Dir dir; std::string body; uint64_t ts_ms; Delivery delivery; };`; `struct IConversationStore { virtual void append(const Message&)=0; virtual bool setDelivery(MsgId, Delivery)=0; virtual std::vector<Message> forPeer(const PeerId&) const=0; virtual std::vector<Message> all() const=0; virtual ~IConversationStore()=default; };`; `MemConversationStore : IConversationStore`.

- [ ] **Step 1: Write the failing tests**:

```cpp
TEST(ConversationStore, AppendSetDeliveryAndForPeer) {
    totem::mesh::MemConversationStore s;
    totem::mesh::PeerId p{{9,9,9,9,9,9}};
    s.append({1, p, totem::mesh::Dir::Out, "hi", 100, totem::mesh::Delivery::Queued});
    EXPECT_TRUE(s.setDelivery(1, totem::mesh::Delivery::Sent));
    EXPECT_FALSE(s.setDelivery(999, totem::mesh::Delivery::Sent));  // unknown id
    ASSERT_EQ(s.forPeer(p).size(), 1u);
    EXPECT_EQ(s.forPeer(p)[0].delivery, totem::mesh::Delivery::Sent);
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R ConversationStore`. Expected: FAIL.
- [ ] **Step 3: Implement** the model and `MemConversationStore` (keep insertion order; `setDelivery` returns false for an unknown id).
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R ConversationStore`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): message model + conversation store"`

---

### Task 5: Wire format (text & ack frames)

**Files:**
- Create: `firmware/core/mesh/wire.{hpp,cpp}`
- Test: `firmware/tests/mesh/test_wire.cpp`

**Interfaces:**
- Consumes: Task 2 types.
- Produces: `enum class FrameType : uint8_t { Text=0, Ack=1 };`; `struct Frame { uint8_t version; FrameType type; MsgId id; PeerId from; PeerId to; uint64_t ts; std::string body; };`; `std::vector<uint8_t> encode(const Frame&);` and `std::optional<Frame> decode(const std::vector<uint8_t>&);`. Binary layout (fixed, little-endian): `version(u8) type(u8) id(u64) from(6) to(6) ts(u64) body_len(u16) body(len)`. `kMaxBody = 180`. Encoding a body > `kMaxBody` returns an **empty vector** (caller treats as error); `decode` returns `nullopt` for short buffers, unknown version, unknown type, or `body_len` exceeding the remaining bytes.

- [ ] **Step 1: Write the failing tests**:

```cpp
TEST(Wire, RoundTripTextFrame) {
    totem::mesh::Frame f{1, totem::mesh::FrameType::Text, 7, {{1,1,1,1,1,1}}, {{2,2,2,2,2,2}}, 123, "hello"};
    auto bytes = totem::mesh::encode(f);
    ASSERT_FALSE(bytes.empty());
    auto g = totem::mesh::decode(bytes);
    ASSERT_TRUE(g.has_value());
    EXPECT_EQ(g->id, 7u); EXPECT_EQ(g->body, "hello"); EXPECT_EQ(g->to, f.to);
}
TEST(Wire, OverLongBodyRejectedAndMalformedDecodes) {
    totem::mesh::Frame f{1, totem::mesh::FrameType::Text, 1, {}, {}, 0, std::string(181,'x')};
    EXPECT_TRUE(totem::mesh::encode(f).empty());        // > kMaxBody
    EXPECT_FALSE(totem::mesh::decode({0x01}).has_value());            // short
    EXPECT_FALSE(totem::mesh::decode(std::vector<uint8_t>(40,0xFF)).has_value()); // bad version/len
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R Wire`. Expected: FAIL.
- [ ] **Step 3: Implement** `encode`/`decode` per the layout. Note in a comment that on hardware this frame rides inside MeshCore's app payload (envelope TBD at adapter time) and may become canonical CBOR; the interface stays the same.
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R Wire`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): text/ack wire frame encode+decode"`

---

### Task 6: NFC contact-card (NDEF)

**Files:**
- Create: `firmware/core/mesh/contact_card.{hpp,cpp}`
- Test: `firmware/tests/mesh/test_contact_card.cpp`

**Interfaces:**
- Consumes: Task 2 types, `Contact` (Task 3).
- Produces: `std::vector<uint8_t> encodeCard(const PublicKey&, const PeerId&, const std::string& name);` and `std::optional<Contact> decodeCard(const std::vector<uint8_t>&);` (decoded contact comes back with `trust = Unverified` — the caller/ceremony sets `Verified`). An NDEF external-type record (type `totem.dev:contact`) wrapping `version(u8) pub(32) id(6) name_len(u8) name`. `decodeCard` returns `nullopt` on short/wrong-type/over-long-name input and never throws.

- [ ] **Step 1: Write the failing tests**:

```cpp
TEST(ContactCard, RoundTripAndMalformed) {
    totem::mesh::PublicKey pub{}; pub[0]=0xAB;
    totem::mesh::PeerId id{{1,2,3,4,5,6}};
    auto card = totem::mesh::encodeCard(pub, id, "Dalia");
    auto c = totem::mesh::decodeCard(card);
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->pub[0], 0xAB); EXPECT_EQ(c->name, "Dalia");
    EXPECT_EQ(c->trust, totem::mesh::Trust::Unverified);
    EXPECT_FALSE(totem::mesh::decodeCard({0x00,0x01}).has_value());
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R ContactCard`. Expected: FAIL.
- [ ] **Step 3: Implement** `encodeCard`/`decodeCard` with the NDEF external-type record wrapper per the layout.
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R ContactCard`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): NFC contact-card NDEF encode+decode"`

---

### Task 7: IMeshStack + SimMeshAdapter + RadioArbiter

**Files:**
- Create: `firmware/core/mesh/mesh_stack.hpp` (`PeerId`-using `MeshPacket`, `IMeshStack`), `firmware/core/mesh/sim_mesh_adapter.{hpp,cpp}`, `firmware/core/mesh/radio_arbiter.{hpp,cpp}`
- Test: `firmware/tests/mesh/test_sim_mesh_adapter.cpp`

**Interfaces:**
- Consumes: Task 2 types.
- Produces: `struct MeshPacket { std::vector<uint8_t> bytes; PeerId from; };`; `struct IMeshStack { virtual const PeerId& self() const=0; virtual bool send(const std::vector<uint8_t>& frame, const PeerId& to)=0; virtual void setOnReceive(std::function<void(const MeshPacket&)>)=0; virtual void poll()=0; virtual ~IMeshStack()=default; };`; `SimMeshAdapter : IMeshStack` with test hooks `void injectInbound(const PeerId& from, std::vector<uint8_t> bytes);` and `std::vector<std::pair<PeerId,std::vector<uint8_t>>> takeOutbound();` (drains the transmit log). `class RadioArbiter { void setStack(IMeshStack*); IMeshStack& current(); void pump(); };` (pump calls `current().poll()`).

- [ ] **Step 1: Write the failing tests**:

```cpp
TEST(SimMeshAdapter, SendIsObservableAndInjectDelivers) {
    totem::mesh::SimMeshAdapter a({{1,1,1,1,1,1}});
    std::vector<totem::mesh::MeshPacket> got;
    a.setOnReceive([&](const totem::mesh::MeshPacket& p){ got.push_back(p); });
    EXPECT_TRUE(a.send({0xDE,0xAD}, {{2,2,2,2,2,2}}));
    auto out = a.takeOutbound();
    ASSERT_EQ(out.size(), 1u); EXPECT_EQ(out[0].second, (std::vector<uint8_t>{0xDE,0xAD}));
    a.injectInbound({{2,2,2,2,2,2}}, {0xBE,0xEF});
    a.poll();
    ASSERT_EQ(got.size(), 1u); EXPECT_EQ(got[0].bytes, (std::vector<uint8_t>{0xBE,0xEF}));
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R SimMeshAdapter`. Expected: FAIL.
- [ ] **Step 3: Implement** the interface, `SimMeshAdapter` (record outbound; queue injected inbound delivered on `poll()` via the callback), and the thin `RadioArbiter`.
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R SimMeshAdapter`. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): IMeshStack + SimMeshAdapter + RadioArbiter"`

---

### Task 8: MeshService — receive path (TOFU, ack-reply, events)

**Files:**
- Create: `firmware/core/services/mesh_service.{hpp,cpp}`
- Test: `firmware/tests/services/test_mesh_service_rx.cpp`

**Interfaces:**
- Consumes: `ferrum::Bus` (Task 1), `Service`/`ServiceContext` (Phase 0), Tasks 2–7.
- Produces: `class totem::MeshService : public Service`. Constructed with an `Identity`, an `IContactStore&`, an `IConversationStore&`, and a `RadioArbiter&`. On `start(ctx)` it sets the stack's `onReceive` to its handler and stores the bus. Receive handler: `decode` the frame; **Text** → TOFU-ensure the sender contact (add `Unverified` if unknown, emit `mesh.contact`), append an `In`/`Acked` message (emit `mesh.message`), and **send an ack frame back**; **Ack** → `setDelivery(id, Acked)` on the matching outbound message (emit `mesh.delivery`); unknown-id ack or malformed frame → ignored, no event, no throw. **Acks are never acked.**

- [ ] **Step 1: Write the failing tests** (covers Review Focus — malformed, ack loop):

```cpp
TEST(MeshServiceRx, InboundTextCreatesContactMessageAndAcks) {
    ferrum::Bus bus; totem::boards::SimBoard board; totem::ServiceContext ctx{bus, board};
    totem::mesh::MemContactStore cs; totem::mesh::MemConversationStore ms;
    totem::mesh::SimMeshAdapter adapter({{1,1,1,1,1,1}}); totem::mesh::RadioArbiter radio; radio.setStack(&adapter);
    totem::MeshService svc(totem::mesh::Identity::deterministic(1), cs, ms, radio); svc.start(ctx);
    int msgs=0, contacts=0;
    bus.subscribe("mesh.message",[&](auto&){msgs++;}); bus.subscribe("mesh.contact",[&](auto&){contacts++;});
    totem::mesh::PeerId from{{2,2,2,2,2,2}};
    adapter.injectInbound(from, totem::mesh::encode({1,totem::mesh::FrameType::Text,42,from,adapter.self(),9,"yo"}));
    adapter.poll();
    EXPECT_EQ(msgs,1); EXPECT_EQ(contacts,1);
    ASSERT_NE(cs.get(from),nullptr); EXPECT_EQ(cs.get(from)->trust, totem::mesh::Trust::Unverified);
    auto out = adapter.takeOutbound();                 // an ack was sent
    ASSERT_EQ(out.size(),1u);
    auto ack = totem::mesh::decode(out[0].second); ASSERT_TRUE(ack); EXPECT_EQ(ack->type, totem::mesh::FrameType::Ack);
}
TEST(MeshServiceRx, MalformedAndStrayAckIgnoredNoAckLoop) {
    /* inject garbage bytes -> poll -> no events, no outbound;
       inject an Ack for an unknown msg_id -> no outbound (acks are never acked) */
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R MeshServiceRx`. Expected: FAIL.
- [ ] **Step 3: Implement** the service construction, `start`, and the receive handler. Fill in the second test's body per its comment. Payloads for `mesh.*` events are `ferrum::Value::Map`s (peer id bytes, body, delivery as int, trust as int).
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R MeshServiceRx`, then full suite. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): MeshService receive path (TOFU + ack + events)"`

---

### Task 9: MeshService — send path + delivery state machine

**Files:**
- Modify: `firmware/core/services/mesh_service.{hpp,cpp}`
- Test: `firmware/tests/services/test_mesh_service_tx.cpp`

**Interfaces:**
- Consumes: everything from Task 8.
- Produces: a `mesh.send` command handler registered on the bus (`Tier::T1`), and `MeshService::tick(uint64_t now_ms)` driving retransmits. `send(peer, body)`: reject body > `kMaxBody` with a defined result/log and **no transmit**; else append an `Out`/`Queued` message (emit `mesh.message`), transmit the text frame, set `Sent` (emit `mesh.delivery`). Retransmit: if no ack after `kAckTimeoutMs`, re-send (up to `kMaxRetries`), then `Failed`. Time comes from the `now_ms` argument (a fake clock in tests), never a real sleep. A `NowFn` (injectable clock) backs any internal timestamping.

- [ ] **Step 1: Write the failing tests** (covers Review Focus — over-long body, delivery states):

```cpp
TEST(MeshServiceTx, SendTransmitsAndAckAdvancesDelivery) {
    /* build svc as in Rx test; dispatch mesh.send{peer,"hi"} (Source::Local);
       assert one outbound text frame, message delivery == Sent;
       inject a matching Ack, poll -> delivery == Acked, a mesh.delivery event fired. */
}
TEST(MeshServiceTx, NoAckRetriesThenFails) {
    /* send; advance tick() past kAckTimeoutMs kMaxRetries times with no ack;
       assert retransmits occurred then delivery == Failed. */
}
TEST(MeshServiceTx, OverLongBodyNotTransmitted) {
    /* dispatch mesh.send with a 200-char body; assert no outbound and a non-OK result. */
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R MeshServiceTx`. Expected: FAIL.
- [ ] **Step 3: Implement** the `mesh.send` handler, the outbound-pending table keyed by `MsgId`, and `tick(now_ms)` retransmit/fail logic with `kAckTimeoutMs`/`kMaxRetries` constants. Fill the three test bodies.
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R MeshServiceTx`, then full suite. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): MeshService send path + delivery state machine"`

---

### Task 10: MeshService — tap-to-trust + identity reset

**Files:**
- Modify: `firmware/core/services/mesh_service.{hpp,cpp}`
- Test: `firmware/tests/services/test_mesh_service_trust.cpp`

**Interfaces:**
- Consumes: everything from Tasks 8–9, `contact_card` (Task 6), `hal::IHaptics` (Phase 0, via the board).
- Produces: `MeshService::onNfcCard(const std::vector<uint8_t>& cardBytes)` — decode; on success add/upgrade the contact to **`Verified`** (emit `mesh.contact`), fire a confirm haptic; on failure fire a distinct haptic, no contact change. A `contact.verify {peer}` command (`Tier::T2`) that upgrades an existing contact. A `mesh.identity.reset` command (`Tier::T3`).

- [ ] **Step 1: Write the failing tests** (covers Review Focus — trust upgrade not spoofable):

```cpp
TEST(MeshServiceTrust, NfcCardVerifiesContactAndUpgrades) {
    /* pre-add peer as Unverified (via an inbound text as in Rx); build its card with encodeCard;
       svc.onNfcCard(card) -> contact now Verified, mesh.contact emitted, confirm haptic recorded. */
}
TEST(MeshServiceTrust, BadCardDoesNotChangeTrust) {
    /* onNfcCard(garbage) -> no trust change, distinct 'bad card' haptic, no mesh.contact. */
}
TEST(MeshServiceTrust, IdentityResetIsTier3) {
    /* dispatch mesh.identity.reset (Source::External) -> 202/refused, identity unchanged. */
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R MeshServiceTrust`. Expected: FAIL.
- [ ] **Step 3: Implement** `onNfcCard`, the `contact.verify` (T2) and `mesh.identity.reset` (T3) handlers. Use the board's `IHaptics` for confirm/deny. Fill the test bodies (record haptic effects via the sim board's `lastHapticEffect()`).
- [ ] **Step 4: Run; verify it passes** — Run: `ctest --test-dir build -R MeshServiceTrust`, then full suite. Expected: PASS.
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): tap-to-trust verify + Tier-3 identity reset"`

---

### Task 11: Sim UI — conversation list + message view

**Files:**
- Create: `firmware/core/ui/mesh_screen_model.{hpp,cpp}` (LVGL-free), `firmware/core/ui/mesh_screen_lvgl.{hpp,cpp}` (totem_ui)
- Modify: `firmware/app/main_sim.cpp` (wire the mesh service + screen + demo keys), `firmware/tests/CMakeLists.txt`, `firmware/README.md`
- Test: `firmware/tests/ui/test_mesh_screen_model.cpp`

**Interfaces:**
- Consumes: `mesh.*` bus events, Task 8–10 service.
- Produces: `struct totem::ui::ConvRow { std::string name; std::string lastBody; int unread; bool verified; };`; `class MeshScreenModel { void onEvent(const ferrum::Event&); const std::vector<ConvRow>& rows() const; };` updated from `mesh.message`/`mesh.contact`. `MeshScreenLvgl` renders rows with the luxe-tactical tokens (verified = brass, unverified = muted warn glyph) — not unit-tested, verified by running the sim.

- [ ] **Step 1: Write the failing test** (model only, no LVGL):

```cpp
TEST(MeshScreenModel, BuildsRowsFromBusEvents) {
    ferrum::Bus bus; totem::ui::MeshScreenModel m;
    bus.subscribe("mesh.contact",[&](const ferrum::Event& e){ m.onEvent(e); });
    bus.subscribe("mesh.message",[&](const ferrum::Event& e){ m.onEvent(e); });
    /* publish a mesh.contact (peer "A", unverified) then a mesh.message (peer "A", body "hi", In);
       assert rows().size()==1, rows()[0].lastBody=="hi", verified==false, unread>=1. */
}
```

- [ ] **Step 2: Run; verify it fails** — Run: `ctest --test-dir build -R MeshScreenModel`. Expected: FAIL.
- [ ] **Step 3: Implement** `MeshScreenModel::onEvent` (map `mesh.contact`/`mesh.message` payloads into rows; track unread + verified), fill the test, then `MeshScreenLvgl` and the `main_sim` wiring: register `MeshService` in the container with a `SimMeshAdapter`, call its `tick(now)`/`pump()` in the loop, add keys to inject an inbound message and to simulate an NFC card tap (call `onNfcCard` with a built card), and show the mesh screen (crown scrolls conversations). Update README keybindings.
- [ ] **Step 4: Run tests, then the sim** — Run: `ctest --test-dir build -R MeshScreenModel` (PASS), full suite (PASS), then `./build/totem_sim`: inject a message → it appears; simulate a tap → the contact shows verified (brass).
- [ ] **Step 5: Commit** — `git commit -am "feat(mesh): sim conversation list + message view + demo keys"`

---

## Self-Review

**1. Spec coverage.** Identity/contact/trust → Tasks 2,3 (+10 for verify). Message model + delivery state machine → Tasks 4,9. Wire format → Task 5. NFC tap-to-trust → Tasks 6,10. `IMeshStack`/`SimMeshAdapter`/`RadioArbiter` → Task 7. `MeshService` + bus contract → Tasks 8–10. Security (`max(cmd.tier, registered)` + external source refusal + received-frame-can't-elevate + T3 identity reset) → Tasks 1,10. Sim UI → Task 11. Deferred items (phone/BLE, durable storage, tactical features, RNode mode, MeshCoreAdapter+SX1262) are correctly absent. No in-scope requirement is unassigned.

**2. Step scan.** Each code step carries a signature + file; code blocks are test assertions or the fixed wire/card byte layouts the tests read. Tasks 8–11 carry prose-described test bodies with explicit assertions to fill (the fixtures are mechanical given the signatures) — not "add tests", but named cases with stated asserts. No decision-free lines.

**3. Type consistency.** `PublicKey`/`PrivateKey`/`PeerId` (Task 2) used verbatim throughout; `Trust`/`Contact`/`IContactStore` (Task 3) reused in 8/10/11; `Delivery`/`Message`/`IConversationStore` (Task 4) reused in 8/9; `Frame`/`encode`/`decode`/`kMaxBody` (Task 5) reused in 8/9; `encodeCard`/`decodeCard` (Task 6) reused in 10; `IMeshStack`/`SimMeshAdapter`/`RadioArbiter` (Task 7) reused in 8–11; `ferrum::Source` + new dispatch (Task 1) relied on by 8–10. `mesh.message`/`mesh.delivery`/`mesh.contact` topics consistent between producer (8–10) and consumer (11).

**4. Review Focus coverage.** Malformed frame/card → Tasks 5,6,8 tests. Over-long body → Tasks 5,9 tests. Ack loop/amplification → Task 8 test. External privileged command → Task 1 test. Trust downgrade/spoof → Tasks 3,10 tests. All five pinned.

**5. Proportion.** Plan length tracks the spec's messaging slice; code blocks are tests and two fixed byte layouts, not implementations. Acceptable.
