# TOTEM Firmware — Mesh & Comms Feature Spec (Spec #2)

*Date: 2026-11-02. Status: design, approved in brainstorming; pending written-spec review.*
*Builds on the platform spec `docs/firmware-os-architecture-spec.md` (Spec #1) and the
Phase 0 OS skeleton (Ferrum bus, HAL, services, simulator).*

This is the **first mesh feature spec**. It covers the **messaging foundation**:
peer-to-peer encrypted text over a LoRa mesh, an identity/contact/trust model, and
**NFC tap-to-trust** key exchange. It is **simulator-first** — everything here is built
and TDD'd on the desktop sim via a fake mesh adapter; the real MeshCore-on-SX1262 bring-up
is a clearly-marked hardware phase whose interface contract this spec fixes.

> **Explicitly deferred to their own specs** (so this one stays reviewable):
> - **Phone/BLE connectivity** — ANCS notifications, Gadgetbridge, the web companion. This
>   spec is TOTEM-to-TOTEM LoRa messaging only.
> - **Durable/encrypted message storage** — the seal-only life-log. This spec defines the
>   message model and an in-memory store behind an interface; persistence hangs off that
>   interface in the security-vault spec.
> - **Tactical features** — friend radar, breadcrumbs, CASEVAC SOS, HeartChat. Each is a
>   follow-on mesh spec that consumes the `MeshService` built here.
> - **RNode-modem mode** (watch as a KISS modem for a phone running Reticulum) — a small
>   follow-on once the hardware `IMeshStack` exists.

---

## 0. Decisions locked

| Area | Decision |
|---|---|
| First mesh spec scope | **Messaging core + contacts + tap-to-trust**, simulator-first. |
| On-watch stack | **MeshCore (MIT)** via a `MeshCoreAdapter` behind `IMeshStack` (hardware phase). |
| Sim backend | **`SimMeshAdapter`** — in-process fake channel; makes messaging TDD-able with no radio. |
| Identity | A per-device keypair (Ed25519/X25519-style key *types*; test keys in the sim). |
| Trust model | Contacts are **Unverified (TOFU)** or **Verified** (confirmed by an NFC tap). |
| Message storage | In-memory behind `IConversationStore`; durable backend is the security-vault spec's job. |
| Phone path | **Out of scope** (separate spec). |
| Security | Move Ferrum `dispatch` to `max(cmd.tier, registered)` here — first external transport. |

---

## 1. Architecture

Four units, each behind an interface, each testable in isolation. All live under
`firmware/core/mesh/` except the service (which lives with the other services).

```
 UI / Ferrum commands
        │  mesh.send / contact.verify ...
        ▼
 ┌───────────────┐   mesh.message / mesh.delivery / mesh.contact (bus events)
 │  MeshService  │──────────────────────────────────────────────▶ UI, log, features
 │  identity ·   │
 │  contacts ·   │        ┌──────────────┐
 │  conversations│───────▶│ RadioArbiter │───────▶ IMeshStack
 └───────────────┘        └──────────────┘          ├── SimMeshAdapter  (sim: fake channel)
                                                     └── MeshCoreAdapter (hw: MeshCore+SX1262)
```

### 1.1 `IMeshStack` (the backend seam)
`firmware/core/mesh/mesh_stack.hpp`
- `struct MeshPacket { std::vector<uint8_t> bytes; PeerId from; /* rssi, snr optional */ };`
- `IMeshStack`:
  - `const Identity& identity() const;`
  - `bool send(const std::vector<uint8_t>& frame, PeerId to);` — enqueue a frame for transmit.
  - `void setOnReceive(std::function<void(const MeshPacket&)>);` — delivery callback.
  - `void poll();` — drive the backend one step (deliver queued inbound, advance TX).
- One backend is active at a time; switching is the RadioArbiter's job (future RNode mode).

### 1.2 `SimMeshAdapter` (the test backend)
`firmware/core/mesh/sim_mesh_adapter.{hpp,cpp}`
- Implements `IMeshStack` over an in-process channel. Test/host code can:
  - `injectInbound(PeerId from, bytes)` — a packet "arrives over the air".
  - `takeOutbound()` — inspect what the stack transmitted (the frames `send()` produced).
  - `setAckMode(...)` — auto-ack, drop, or manual, to drive delivery-state tests.
- No threads, no radio, deterministic. This is what makes the whole messaging layer
  TDD-able on the desktop sim.

### 1.3 `RadioArbiter`
`firmware/core/mesh/radio_arbiter.{hpp,cpp}`
- Owns the single active `IMeshStack` and mediates access (a mutex on hardware; trivial in the
  sim). For this spec it is thin — `current()` returns the active stack and `pump()` calls its
  `poll()`. It exists now so later specs (RNode mode, Armory sub-GHz) slot in without
  reworking `MeshService`.

### 1.4 `MeshService`
`firmware/core/services/mesh_service.{hpp,cpp}` — a `totem::Service` on the Ferrum bus.
- Owns the `Identity`, the `IContactStore`, and the `IConversationStore`.
- Translates Ferrum commands into sends; translates inbound packets into conversation updates
  and `mesh.*` bus events.
- Drives delivery state (retransmit until ack / fail).

### 1.5 Bus contract (topics & commands)
- **Events** (`ferrum::Event`): `mesh.message` (a received or state-changed message),
  `mesh.delivery` (delivery-state change for an outbound message), `mesh.contact` (contact
  added/trust-upgraded), `mesh.identity` (local identity ready).
- **Commands** (`ferrum::Command`, typed, tiered): `mesh.send {peer, body}` (T1),
  `contact.add {pubkey, name}` (T1), `contact.verify {pubkey}` (T2 — trust upgrade),
  `mesh.identity.reset` (**T3** — destroys identity; crown-latch required).

---

## 2. Identity & contacts

### 2.1 Identity (`firmware/core/mesh/identity.hpp`)
- `struct Identity { PublicKey pub; PrivateKey priv; PeerId id; };` where `PeerId` is a short
  stable id derived from `pub` (a hash prefix). Real key *types* (32-byte X25519/Ed25519-shaped
  byte arrays); the sim generates deterministic test keys, hardware generates from the RNG and
  stores in NVS. **No private key ever leaves the device or appears in a log/bus event.**
- Key generation and the pub→PeerId derivation are pure functions → unit-tested.

### 2.2 Contacts (`firmware/core/mesh/contact.hpp`, `IContactStore`)
- `enum class Trust { Unverified, Verified };`
- `struct Contact { PublicKey pub; PeerId id; std::string name; Trust trust; };`
- `IContactStore`: `add(Contact)`, `get(PeerId)->const Contact*`, `list()`, `setTrust(PeerId, Trust)`.
  In-memory `MemContactStore` for now; durable store later.
- **TOFU rule:** a message from an unknown peer auto-creates an `Unverified` contact (trust-on-
  first-use). An NFC tap (or an explicit `contact.verify`) upgrades it to `Verified`. The UI must
  visibly distinguish the two (verified gets the brass accent; unverified a muted warning glyph).

---

## 3. Messaging

### 3.1 Model (`firmware/core/mesh/message.hpp`, `IConversationStore`)
- `enum class Dir { In, Out };`
- `enum class Delivery { Queued, Sent, Acked, Failed };`
- `struct Message { MsgId id; PeerId peer; Dir dir; std::string body; uint64_t ts_ms; Delivery delivery; };`
- A **Conversation** groups messages by `peer`. `IConversationStore`: `append(Message)`,
  `setDelivery(MsgId, Delivery)`, `forPeer(PeerId)->std::vector<Message>`, `all()`.

### 3.2 Wire format (`firmware/core/mesh/wire.{hpp,cpp}`)
- A compact binary text-message frame: `{version, msg_id, from PeerId, to PeerId, ts, body}`,
  CBOR-encoded (reuse the project's CBOR conventions). Encode/decode are pure → unit-tested
  round-trip, including a malformed-frame path that must not throw past the decoder.
- Body length is bounded (LoRa payload cap); over-long bodies are rejected with a defined error,
  never truncated silently.

### 3.3 Send / receive / delivery state machine
- **Send** (`mesh.send` command): build a `Message{dir=Out, delivery=Queued}`, append to the
  conversation (emit `mesh.message`), encode the frame, hand to `RadioArbiter.current().send()`,
  move to `Sent` (emit `mesh.delivery`). On a received **ack** for that `msg_id` → `Acked`.
  After N retransmits with no ack → `Failed`. Retransmit cadence is a parameter (tested with a
  fake clock), not a hard-coded sleep.
- **Receive** (`IMeshStack` callback): decode the frame; if it's a text message, TOFU-ensure the
  contact, append `Message{dir=In, delivery=Acked}`, emit `mesh.message`, and send an ack frame
  back. If it's an ack, advance the matching outbound message's delivery state.

### 3.4 What the tests pin (all via `SimMeshAdapter`)
- Inbound text packet → a `mesh.message` event with the right peer/body, and an **ack frame was
  transmitted** (assert via `takeOutbound()`).
- Unknown sender → an `Unverified` contact is auto-created and a `mesh.contact` event fires.
- `mesh.send` → the adapter saw an encoded frame; delivery goes `Queued→Sent`; a simulated ack
  drives `Sent→Acked`; `setAckMode(drop)` + exhausted retransmits drive `→Failed`.
- Over-long body → rejected with the defined error, no transmit.
- Malformed inbound frame → dropped, no crash, no spurious event.

---

## 4. NFC tap-to-trust

### 4.1 Contact-card NDEF format (`firmware/core/mesh/contact_card.{hpp,cpp}`)
- Defines a TOTEM **contact card** as an NDEF record: an external-type record
  (`totem.dev:contact`) carrying `{version, pubkey (32 B), PeerId, display name}`.
- `encodeCard(Identity)->bytes` and `decodeCard(bytes)->std::optional<Contact>` are pure →
  unit-tested round-trip + malformed/short/wrong-type inputs returning `nullopt` (never throw).

### 4.2 The ceremony
- On an NFC tap, the `INfc` layer yields the peer's card bytes; `MeshService` decodes it, then
  **adds the contact as `Verified`** (or upgrades an existing `Unverified` one), emits
  `mesh.contact`, and fires a `DRV2605L` haptic confirm. A decode failure fires a distinct
  "bad card" haptic and no contact change.
- The `INfc` hardware calls are stubbed in the sim; the decode→verify→event logic is fully
  unit-tested by feeding card bytes directly. This is the TOFU-MITM defense: a key confirmed
  skin-to-skin can't be spoofed over the air.

---

## 5. Simulator vs. hardware phase

### 5.1 Built + tested now (desktop sim, TDD)
`IMeshStack` + `SimMeshAdapter` + `RadioArbiter`; `Identity`, `IContactStore`/`MemContactStore`,
`IConversationStore`/`MemConversationStore`; the CBOR wire format and the NDEF contact card
(encode/decode); `MeshService` with the full delivery state machine and TOFU/verify logic; all
bus topics and typed commands; and a **sim UI**: a conversation-list glance and a message view,
wired to `mesh.*` events like the Phase-0 face, with keybindings to inject an inbound message and
simulate a tap for live demo.

### 5.2 Hardware phase (specified, not built here)
- **`MeshCoreAdapter`** implements `IMeshStack` by adapting MeshCore's abstract `Radio`,
  `MillisecondClock`, `PacketManager` and Arduino `Stream` dependencies to the TOTEM HAL
  (`IRadio` over SX1262) and the ESP-IDF build. Its contract: same `send`/`setOnReceive`/`poll`
  surface; MeshCore identities/addressing map to our `PeerId`. This is the "MeshCore shim effort"
  flagged as a Phase-1 spike in the platform spec's open risks.
- SX1262 bring-up (TCXO, RF switch, matching) on the T-Watch Ultra; Wake-on-CAD from the power
  profile. Mapping MeshCore's on-air crypto to our `Verified`/`Unverified` trust display.

---

## 6. Security

- **Close the Ferrum tier gap here.** `MeshService` is the first subsystem to turn
  *externally-originated* input (a received mesh frame) into actions. Per the platform spec and
  the Task-4 forward note, change `Bus::dispatch` to gate on **`max(cmd.tier, registered required)`**
  (or reject under-privileged callers) before any mesh-received command path is wired, and give
  received frames a source tag so they can never self-elevate. A received frame must only ever
  produce data/events — never a Tier-2/3 command execution — in this spec.
- Private keys never appear in bus events, logs, or `takeOutbound()` output (a test asserts the
  identity's private bytes never appear in any emitted frame).
- `mesh.identity.reset` is **Tier 3** (crown-latch) — it destroys the device identity.

---

## 7. Open risks & checks

1. **MeshCore shim effort** — adapting Arduino `Stream`/crypto to ESP-IDF is real work; spike it
   on the T-Watch Ultra before committing the hardware adapter (platform-spec risk #4).
2. **Wire-format vs. MeshCore framing** — our CBOR text frame must ride inside whatever MeshCore
   exposes as an app payload; confirm the usable payload size and framing when the adapter lands.
   The sim uses our frame directly; the hardware phase may need an envelope.
3. **PeerId collision** — a hash-prefix `PeerId` can collide; define the prefix length and the
   collision behavior (full-pubkey compare on match) in the identity unit.
4. **Ack amplification** — auto-acking every inbound message must not create loops or burn duty
   cycle; acks are never themselves acked, and are rate-limited per peer.
5. **Trust-display integrity** — the UI must never show `Verified` for a contact whose
   verification came from anything but an NFC tap or explicit user action.

---

## 8. References
- Platform spec: `docs/firmware-os-architecture-spec.md` (§4 Comms & mesh; §6 Security).
- Phase 0 plan/code: `docs/firmware-phase0-implementation-plan.md`, `firmware/` (the bus,
  services, HAL, and sim this builds on).
- MeshCore (MIT, the hardware-phase stack): https://github.com/meshcore-dev/MeshCore
