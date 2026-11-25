# TOTEM R3 — Security & Crypto (design spec)

**Cycle:** R3 of the remediation roadmap (`docs/sota-audit-2026-11-04.md` §4).
**Goal:** reshape the security/crypto design *before* real cryptography is written — so the still-
placeholder pieces land in the right shape — and implement the parts that run and are tested in the
**desktop simulator**. Hardware-root-of-trust provisioning is **designed here but implemented in the
hardware phase** (the user drives hardware; see `docs/firmware-completion-roadmap.md` §0a).

**Spec it implements against:** the security audit (`docs/sota-audit-2026-11-04.md` §4).

## Global constraints
- C++17, LVGL-free `totem_core`. New third-party code limited to a single, audited, public-domain
  crypto primitive library (**Monocypher**, ~2k LOC, CC0/BSD-2) fetched via CMake; no libsodium/OpenSSL.
- **Preserve every existing security invariant test** (fail-closed tiers, 202/403/404, the single
  `Confirmed` mint site, Local-only `security.request`, the no-`open()` sealer). The suite is the gate.
- The **no-decrypt** rule is permanent: `ISealer` never gains `open()`/`unseal()`; the device holds only
  the owner's **public** key.
- Crypto-agility: every sealed segment, wire frame, and trust card carries a leading **algorithm-ID byte**.

## 1. Real sealer — age-compatible, hybrid-PQ, forward-secret (sim-implementable)
Replace the toy `SimSealer` (LCG-XOR, loudly labelled NON-crypto) with a real sealer, keeping `SimSealer`
as a labelled stub for pure data-flow tests.

**API shape — move from stateless per-record to epoch/segment** (the audit's key point: per-record
hybrid KEM adds ~1.1 KB/record; per-segment adds ~1.6 KB once):
```
beginSegment(ownerPub) -> SegmentWriter      // one age header, one ephemeral file key (RAM only)
  append(record)                             // STREAM ChaCha20-Poly1305 chunk
closeSegment() -> SealedSegment              // flush, zeroize the file key
```
- **Classical profile:** age `X25519` recipient; payload = age **STREAM** (ChaCha20-Poly1305, 64 KiB
  chunks). Monocypher provides X25519 + ChaCha20-Poly1305 + BLAKE2b; HKDF via the age recipe.
- **PQ profile (default where size allows):** age v1.3 `mlkem768x25519` recipient (hybrid). ML-KEM-768
  via a vetted embedded impl (`mlkem-native`) — **flagged: add in a later increment**; the classical
  profile ships first, selected by the algorithm-ID byte.
- **Forward secrecy:** the segment file key lives only in RAM until `closeSegment()`, then is
  `explicit_bzero`'d — the "live-RAM-window only" guarantee the vault already promises.
- **Output is real age** so the owner decrypts off-device with the standard `age` tool. Golden vectors:
  seal a known plaintext to a known test X25519 recipient, decrypt with `age` in a fixture, byte-compare.
- `ISealer`/`SealedRecord` stay; add `ISealer`-level `beginSegment/closeSegment` (default-adapted so the
  per-record `seal()` still compiles for the stub). `SealedLog` moves to segment framing.

**As built (C-1).** The hybrid profile is X-Wing (draft-connolly-cfrg-xwing-kem-11: ML-KEM-768 + X25519),
algorithm byte `0x02`, in `core/security/xwing_sealer.hpp`, which holds the wire layout. It is not age
format; like `0x01` it is opened by `web/codec/sealed_log.js`. The owner key's length chooses the profile
(32 bytes `0x01`, 1216 bytes `0x02`, anything else refused). One encapsulation opens a segment of at most
64 records; the segment key is in RAM only and is wiped when the segment closes, including when trust
locks. Cost with the 4-byte export frames: 1130 bytes per segment plus 22 bytes + N per record, against
77 bytes + N per record for `0x01`. The `TSL1` envelope is unchanged: a segment header is one more chained
entry, so the signed count counts entries. mlkem-native v2.0.0 (portable C) is built without key
generation, decapsulation or randombytes for the firmware. Forward secrecy is per segment, not per
record: RAM taken while a segment is open exposes that segment.

## 2. Sealed-log authentication + integrity chain (sim-implementable)
Today anyone with the public key can forge a "sealed" record, and a plain concatenation can be
tail-truncated undetectably.
- Each segment's first chunk carries `{epoch, counter, H(prev segment)}` (BLAKE2b) — a hash chain.
- A device **Ed25519** signature over the segment hash (device pubkey registered at companion pairing).
- A **final-record marker** per segment so a crash can't masquerade as a clean stop.
- **Anchor**: emit a signed checkpoint (chain head) to the phone over the companion link, defeating
  truncation. (The anchor transport is the Web companion, R8; the chain + signature are R3.)

## 3. Unforgeable `Confirmed` — the `ConfirmTicket` (sim-implementable, keystone)
`ferrum::Source::Confirmed` is currently a plain enum value: "sole mint site" is enforced by convention
+ tests, so any wire decoder that fills a `Command` directly, or a memory bug, could forge it.
Make it **unforgeable by construction**:
- Remove `source` from any wire/CBOR schema; **ingress always stamps `External`**.
- Introduce a **move-only `ConfirmTicket`** constructible **only** by `SecurityService` (via `friend` or
  a private-key-type passkey idiom), minted solely in `confirmCommitted_` after a Local crown-hold.
- Add `Bus::dispatchConfirmed(Command, ConfirmTicket&&)`; the ordinary `dispatch(Command)` can no longer
  reach a T3 handler (a T3 `Command` without a ticket returns 202, exactly as today).
- Net effect preserves every current latch test (same 202/one-mint-site behavior) while making forgery a
  compile error, not a convention. **Fuzz the CBOR decoder** to prove it can't synthesize a ticket.

## 4. Full-pubkey contact keying + key-change alerts (sim-implementable)
`PeerId` is a 48-bit FNV/splitmix hash and the contact store is keyed by it → 2^48 vanity-grind
collision / TOFU poisoning; a differing pubkey for a known id is silently dropped.
- Key the contact store on the **full 32-byte public key**; keep the 6-byte id for routing/display only.
- On a known id presenting a **different** pubkey, raise a **key-change alert** (never silent).
- Add a safety-number / SAS comparison value for non-NFC verification.
- Replace the placeholder `peerIdOf` hash with BLAKE2b/SHA-256 (truncation for display only).

## 4a. Per-peer mesh sessions (C-2, implemented on the host)
Code: `core/crypto/noise.*`, `core/mesh/session.*`, `core/services/mesh_service.*`. Wire layout and the
reasons for each bound are in `core/mesh/session.hpp`; the policy is in `core/services/mesh_service.hpp`.
- `Noise_IKpsk2_25519_ChaChaPoly_BLAKE2b` between mutually bound (Verified) contacts, link key as PSK.
  Checked against the cacophony vector and RFC 8439 2.8.2.
- Overhead on top of the 32-byte frame header: version 2 = 41 bytes, version 3 transport = 26. 180 bytes of
  text is 253 and 238 bytes on the air, under the 255 of LoRa. A handshake is 26 + 34 + 126 + 74 = 260 bytes.
- IKpsk2 message 1 does not authenticate the PSK, and the responder has done a Diffie-Hellman before it can
  reject anything. So every control frame carries a MAC under a key of that pair (link key and X25519 of the
  two static keys, cached: one X25519 per bound contact per power cycle, a low-order key included), and
  Handshake1 a token the responder issued less than 40 s ago (Hello / Challenge). Nothing forged or recorded
  reaches X25519 beyond that one, and another holder of the link key is an outsider here. Past 256 contacts
  the least recently heard is derived again, one per 2 s. A card with a low-order key is refused.
- Hellos are answered without a slot to occupy: answered nonces are remembered (32 per contact), one Challenge
  per contact per 4 s answers up to 8 waiting Hellos drawn uniformly, and 1 per second over all contacts (burst
  8) goes to the contact answered longest ago. Retries are new Hellos. Pinned by `SessionLiveness.*`.
- A bound contact that misbehaves spends its own Diffie-Hellman budget (burst 8, one per 2 s) and holds one
  unconfirmed slot, which the oldest gives up when all 8 are taken.
- Time inside is elapsed time: a clock step back stalls nothing for more than 10 s and revives nothing.
- Message ids belong to their bound sender, and start at a random value each power cycle; a text numbered
  without entropy is never transmitted. A version 2 text never counts as a duplicate of a session text. A
  card for an id already Verified with another key is refused.
- The symmetric ratchet steps every 16 messages by the explicit counter. No skipped-message keys are kept.
  There is no DH ratchet: it needs an answer per step, which LoRa does not give. Sessions are replaced by a
  new handshake after 30 min or 768 messages and wiped at 60 min or 1024.
- A bound contact is never sent, and never believed in, version 1 or 2.

Open:
- Version 2 (peers that are not bound) has no freshness: a recording is accepted again once the conversation log no
  longer holds it (a reboot, or 256 newer messages), and any link-key holder can speak as such a peer. It lands
  as an Unverified contact. Pinned by `ReleaseImage.KnownLimitAVersion2RecordingIsAcceptedAgainAfterAReboot`.
- `MeshCore` `MAX_PACKET_PAYLOAD` is 184 (its `src/MeshCore.h`, read 2026-11-24), below LoRa's 255. Version 3
  fits 126 bytes of text in that, version 2 fits 111. The adapter must lower `kMaxBody` or fragment.
- The device clock behind `IClock` must keep counting through sleep, or lifetimes stretch.
- Availability residuals. An outsider replaying D different Hellos of one contact between two answers leaves a
  genuine one a chance of min(1, 8/(D+1)) per 4 s: none lost up to 7; 12 % with the channel full (about 65 at
  SF7, 125 kHz), where plain jamming does more. Measured over 60 seeds with all D played every 50 ms: D <= 8
  connects at the first Hello after the gap (3 s), D = 32 within 15 s, D = 71 median 19 s, p90 75 s, worst
  183 s. A text only waits 20 s before it is reported Failed, so under such a flood it may have to be resent:
  with one Hello every 62 ms, 24 of 40 texts arrived at D = 71, 15 of 40 at D = 200. With recordings of N
  contacts a turn takes up to N s, and this is cheaper than jamming: one Hello a second (about 6 % of the air)
  from 34 recordings of each contact let 9 of 12 texts through at N = 40 and 5 of 12 at N = 80. Each recording
  costs one echo per power cycle until 32 newer ones push it out of memory.
- Sixteen colluding bound contacts can evict another's session (16 sessions, least recently used first) and
  eight can crowd the unconfirmed slots. They were all tapped by the owner.
- The shared link key still lets any holder speak as a peer that is NOT bound, use up that peer's message ids
  (its own text is then acked and not shown), and fill the 256-message log.
- Whoever is tapped first keeps a 48-bit id; a colliding card tapped later is refused, and no contact can be
  removed.

## 5. Re-auth after wrist-loss (design; sim models the policy)
"On-wrist = owner" lets a thief who dons the watch pass the latch. Design: on `TrustMachine` transition
to Locked (wrist off), require a **re-auth factor** before Unlocked — PIN/chord, or paired-phone / NFC
proximity — rate-limited. The sim models the policy + state machine and tests it; the real PIN entry UI
and proximity factor are wired in later. While Locked: cap effective tier and **deny data egress**.

## 6. Hardware root of trust + RNG + duress (DESIGN ONLY — hardware phase)
Specified now so the sim seams fit it; **implemented on hardware by the user's build**, not here:
- Secure Boot v2 (RSA-3072) + Flash Encryption (Release); keys behind the **HMAC peripheral** (eFuse
  blocks 4–9); attestation via the **DS peripheral**. Advisory AR2026-005 → prefer software
  ChaCha20-Poly1305 for long-lived keys over the HW AES block.
- Identity keys + confirm tokens seeded from the **TRNG** (RF on / `bootloader_random_enable()`); remove
  `Identity::deterministic` from production builds. The sim keeps a **seedable** PRNG but the seam takes
  an entropy source so hardware injects the TRNG.
- Duress wipe = crypto-erase of an erasable KEK salt + contacts/identity/ratchet/log. (Design note: flag
  the real legal exposure; the decoy profile is a separate decision.)
- **No external secure element for v1**; reserve an SE050 footprint for a later board rev.

## 7. Task breakdown (sim-first; each ends green)
1. Add Monocypher via CMake; a `crypto/` wrapper (X25519, ChaCha20-Poly1305, BLAKE2b, Ed25519) with
   round-trip + KAT tests.
2. `RealSealer` (classical X25519 age profile) + golden vectors decrypting with the `age` tool fixture;
   `SimSealer` stays the labelled stub.
3. Segment API (`beginSegment/append/closeSegment`) + migrate `SealedLog`; chain + Ed25519 signature +
   final-record marker; tests for forgery-rejection and truncation-detection.
4. `ConfirmTicket` + `Bus::dispatchConfirmed`; remove `source` from ingress; re-run + extend the latch
   invariant tests; CBOR decoder fuzz.
5. Full-pubkey contact store + key-change alert + SAS; migrate `peerIdOf` to BLAKE2b.
6. Re-auth-after-wrist-loss policy state machine + Locked data-egress gate + tests.
7. ML-KEM-768 hybrid profile behind the algorithm-ID byte (optional within R3; may defer to a follow-up).

## 8. Review focus
- Sealing a known plaintext to a known recipient **decrypts with the real `age` tool** (interop, not
  just round-trip).
- A forged `Command{source=Confirmed}` built directly is a **compile error**; a fuzzed CBOR frame cannot
  produce a ticket.
- A tail-truncated or reordered sealed export is **detected** by the chain/final-marker.
- A second pubkey for a known contact **alerts**, never silently replaces or is dropped.
- Every pre-existing security invariant test still passes unchanged.

## 9. Done =
Suite green with the sim-implementable items (1–6) landed and tested, real age interop proven, the
keystone made unforgeable-by-construction, and the hardware-RoT/PQ items specified for the hardware
phase. The sealer is real crypto in the sim; `SimSealer` remains only as a labelled test stub.
