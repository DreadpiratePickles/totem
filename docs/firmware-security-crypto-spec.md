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
