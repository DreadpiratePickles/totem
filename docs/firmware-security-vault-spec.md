# TOTEM Security-Vault — Trust, the Crown-Hold Latch & the Seal (Feature Spec)

**Status:** approved · **Layer:** feature spec, builds on `docs/firmware-os-architecture-spec.md` §6
**Precedents:** mesh / Armory / Wellness specs — same simulator-first, service-on-the-bus shape.

The Security-Vault is TOTEM's **trust backbone**. It completes the half-built security spine the
earlier features left behind: every feature that needed a privileged action parked it at a **Tier-3
`202` challenge** (`armory.self_test`, `mesh.identity.reset`, `wellness.export`) with no way to ever
commit it. This spec builds the **Ferrum 2-phase commit** (arch §6.3) — the physical **crown-hold
latch** that turns those challenges into real, authorized execution — plus the **on-wrist trust
state machine** (§6.1), an append-only **sealed log** envelope (§6.2), and the OUI-Spy **config-lock**
("one-way seal"). All simulator-first and TDD'd on the desktop.

> **This slice is the trust/latch/seal core.** Real X25519/age crypto, the duress wipe (§6.4),
> OTA/dual-slot/secure-boot (§6.5), and open-export formats (§6.6) are deferred (see §8). The sealed
> log here models the **lifecycle and the no-on-device-decrypt property**, not real cryptography.

---

## 0. Why this exists (the deferred seams it closes)

| Parked T3 seam | Feature | What this spec gives it |
|---|---|---|
| `armory.self_test` | Armory | a real path to execute — but ONLY via a Local crown-hold within a timed window |
| `mesh.identity.reset` | mesh | same latch |
| `wellness.export` | Wellness | same latch (bulk health data leaves only after a physical confirm) |

Plus the OUI-Spy **boot config-lock** parity item (arch §6 / OUI-Spy boot-selector): a **one-way
seal** on configuration that only a physical boot-time crown-hold can clear.

---

## 1. Scope

**In scope:**
1. **Bus backbone** — a new `ferrum::Source::Confirmed` + one gate rule: a T3 command from
   `Confirmed` executes; everything else is unchanged (T3 from Local/External still `202`,
   External ≥T2 still `403`). `Confirmed` is mintable **only** by the vault's broker after a valid
   physical confirm.
2. **TrustMachine** (§6.1) — `Locked`/`Unlocked` from an on-wrist liveness signal; removal → `Locked`
   + a zeroize hook; `security.trust` events other services subscribe to.
3. **ConfirmationBroker** (§6.3) — the 2-phase commit: `request(action,args)` → a `Challenge`
   (token + armed window) → a **Local physical** `confirm(token)` within the window → commit; timeout
   / bad token / non-physical confirm / Locked → reject. Pure logic, injected clock.
4. **ConfigLock** — the OUI-Spy one-way seal: `seal()` (irreversible by software), `clearAtBoot(physical)`
   (Local boot-time crown-hold only), `locked()` query; `security.config` events.
5. **SealedLog + ISealer** (§6.2) — append-only records sealed to the owner's **public** key; the
   device holds **no private key**, so it can append + export a sealed blob but can **never read its
   own history back**. `SimSealer` is a documented NON-crypto stand-in behind the real-crypto seam.
6. **SecurityService** — wires the above to the bus; command surface; emits `security.*`; drives the
   lock/countdown haptics; proves the latch end-to-end against a registered T3 action.
7. **Sim UI** — a security screen: lock state, an armed-challenge countdown + "hold crown to confirm",
   the config-lock state, and the sealed-record count; wired into `main_sim`.

**Out of scope — deferred (see §8):** real X25519/age STREAM crypto, duress PIN/wipe, OTA /
dual-slot / secure-boot / anti-rollback, open-export file formats, real secure-element key storage.

---

## 2. Architecture & placement

Three-layer split. New code: `firmware/core/security/` (LVGL-free, `totem_core`),
`firmware/core/services/security_service.*`, `firmware/core/ui/security_screen_*`. The **bus change**
is in `firmware/core/bus/command.hpp` + `bus.cpp` (Phase-0 core — change with care; the existing
invariants must still hold).

```
core/bus/command.hpp   + Source::Confirmed (fail-closed default stays External)
core/bus/bus.cpp        gate: T3 && Confirmed -> run; else T3 -> 202; External&&>=T2 -> 403
core/security/
   trust_machine.*      Locked/Unlocked; onWrist(bool); removal->Locked + zeroize hook
   confirmation.*       Challenge, ConfirmationBroker (request/confirm/tick, injected clock)
   config_lock.*        one-way seal; clearAtBoot(physical); locked()
   sealer.hpp           ISealer (seal(pubkey, plaintext) -> SealedRecord); NO open()/decrypt
   sim_sealer.*         documented NON-crypto stand-in (clearly labeled)
   sealed_log.*         append-only SealedRecord store; count(); exportBlob(); NO read-plaintext
core/services/security_service.*   ties it together; command surface; security.* events; haptics
core/ui/security_screen_model.*    (core) security.* -> lock/countdown/config/seal view
core/ui/security_screen_lvgl.*     (totem_ui) render
```

`SecurityService` owns the TrustMachine, ConfirmationBroker, ConfigLock, and SealedLog; it takes the
`ferrum::Bus&` (via `ServiceContext` on `start`) and re-dispatches confirmed actions through it.

---

## 3. The bus backbone (`command.hpp`, `bus.cpp`)

```cpp
enum class Source : uint8_t { Local, External, Confirmed };  // Confirmed added; default stays External
```
Gate change in `Bus::dispatch`, preserving every existing rule:
1. unknown action → 404 (unchanged).
2. `effective = max(cmd.tier, registered)` (unchanged).
3. **`effective == T3`:** if `cmd.source == Confirmed` → run the handler; else → `202` (unchanged for
   Local/External). *(New: Confirmed is the only way a T3 ever runs.)*
4. `cmd.source == External && effective >= T2` → 403 (unchanged). `Confirmed` is **not** External, so
   a confirmed privileged action runs — this is intentional and is the whole point of the latch.
5. otherwise run (unchanged).

**Invariant (must be tested):** `Confirmed` is never a value any transport can set on an inbound
command. Only `SecurityService`'s broker constructs a `Confirmed` command, and only after a valid
Local physical confirm of an armed, unexpired challenge. External/Local T3 still get `202`; External
≥T2 still gets `403`. The existing Phase-0/mesh/armory/wellness gate tests must all still pass.

---

## 4. TrustMachine (`trust_machine.*`) — §6.1

```cpp
enum class Trust : uint8_t { Locked, Unlocked };
class TrustMachine {
public:
    void onWrist(bool present, uint64_t now_ms);   // liveness signal
    Trust state() const;
    bool zeroizedSince(uint64_t mark) const;        // test hook: were session keys zeroized?
    // ... internal: on present=false transition -> Locked + zeroize session keys
};
```
- `present=true` from `Locked` → `Unlocked`. `present=false` from `Unlocked` → `Locked` **immediately**
  (models the <500 ms auto-lock) + invoke the zeroize hook (clears decrypted session-key material;
  in the sim, flip a flag + clear a buffer, document it).
- The SecurityService emits `security.trust {state}` on every transition; other services (Armory)
  subscribe and abort active sessions on `Locked`.

---

## 5. ConfirmationBroker (`confirmation.*`) — the 2-phase commit, §6.3

```cpp
struct Challenge { uint32_t token; std::string action; ferrum::Value args; uint64_t expiresAt; };
enum class ConfirmResult { Committed, BadToken, Expired, NotArmed, NotPhysical, Locked };
class ConfirmationBroker {
public:
    // Arm a challenge for a T3 action. Requires Trust::Unlocked. Returns the minted token (or
    // std::nullopt if Locked). Mints a fresh, non-guessable-in-practice token; one challenge at a time.
    std::optional<uint32_t> request(const std::string& action, const ferrum::Value& args,
                                    Trust trust, uint64_t now_ms);
    // The physical crown-hold. isLocalPhysical MUST be true (a Local crown-hold); any non-physical
    // confirm is rejected. On a matching, unexpired token while armed -> Committed (caller then
    // re-dispatches the action as Source::Confirmed).
    ConfirmResult confirm(uint32_t token, bool isLocalPhysical, uint64_t now_ms);
    void tick(uint64_t now_ms);          // expire an armed challenge past its window
    bool armed() const; uint64_t remainingMs(uint64_t now_ms) const;
    const Challenge* pending() const;    // for the re-dispatch after Committed
    static constexpr uint64_t kWindowMs = 10000;   // documented arming window
};
```
Rules: one challenge armed at a time (a new `request` replaces/!rejects — document); `confirm` must
be within `[arm, arm+kWindowMs]`; a confirm with `isLocalPhysical==false` → `NotPhysical` (external
transports can request but never confirm); `request` while `Trust::Locked` → nullopt; after
`Committed`, the broker exposes the `pending()` challenge so the service re-dispatches its action with
`Source::Confirmed`, then clears it.

---

## 6. ConfigLock, SealedLog, SecurityService, UI

### 6.1 ConfigLock (`config_lock.*`) — OUI-Spy one-way seal
```cpp
class ConfigLock {
public:
    void seal();                              // one-way: software can never unseal
    bool clearAtBoot(bool isLocalPhysical);   // ONLY a Local boot-time crown-hold clears it; returns success
    bool locked() const;
};
```
Once `seal()`, `locked()` is true and stays true; no command can unseal it. `clearAtBoot(true)` (the
physical boot gesture) clears it; `clearAtBoot(false)` is refused. The SecurityService emits
`security.config {locked}` and exposes the query so config-mutating commands elsewhere can consult it
(wiring each such command behind it is incremental; this spec delivers the lock + the query + events).

### 6.2 SealedLog + ISealer (`sealer.hpp`, `sim_sealer.*`, `sealed_log.*`) — §6.2
```cpp
struct SealedRecord { std::vector<uint8_t> blob; };   // opaque; not openable on-device
struct ISealer { virtual SealedRecord seal(const std::vector<uint8_t>& ownerPubKey,
                                            const std::vector<uint8_t>& plaintext) = 0;
                 virtual ~ISealer() = default; };      // NOTE: no open()/decrypt — by design
class SealedLog {
public:
    SealedLog(ISealer&, std::vector<uint8_t> ownerPubKey);  // device holds the PUBLIC key only
    void append(const std::vector<uint8_t>& plaintext);     // seal + store
    size_t count() const;
    std::vector<uint8_t> exportBlob() const;                // concatenated sealed records, to ship off
};
```
`SimSealer` is a **documented non-cryptographic stand-in** (e.g. length-prefix + a labeled reversible
transform) **explicitly commented as NOT real crypto** — the real age/X25519 STREAM sealer implements
`ISealer` later. The tested property: the device never holds a private key and `SealedLog` exposes no
way to recover plaintext — append + export only (a seized, unlocked watch cannot read its own history).

### 6.3 SecurityService (`security_service.*`)
`class totem::SecurityService : public Service`, `name()=="security"`. `start(ctx)`: store bus+board;
own TrustMachine, ConfirmationBroker, ConfigLock, SealedLog. Commands:
| Command | Tier | Effect |
|---|---|---|
| `security.wrist` `{present:bool}` | T1 (Local) | drive the TrustMachine; emit `security.trust` |
| `security.request` `{action:str, args:map}` | T1 | arm a challenge for a T3 action (needs Unlocked); emit `security.challenge {token, action, ttl}` |
| `security.confirm` `{token:int}` | T1 (**Local only**) | the crown-hold; on Committed, re-dispatch the pending action as `Source::Confirmed`; emit `security.committed {action}`; else `security.rejected {reason}` |
| `security.cancel` `{}` | T1 | drop an armed challenge |
| `security.seal_log` `{data:bytes}` | T1 | append a sealed record; emit `security.sealed {count}` |
| `config.seal` `{}` | **T2** | `ConfigLock::seal()`; emit `security.config {locked:true}` |
| `config.clear` `{}` | **T3** | clear the config-lock — itself a privileged action, so it runs ONLY via the latch (Confirmed), modeling the physical boot-clear |

`tick(now_ms)` expires challenges (emit `security.rejected {expired}` on expiry) and publishes the
countdown. `security.confirm` arriving as `Source::External` is refused (not a physical confirm) →
`security.rejected {not_physical}`. On `Locked` the service zeroizes + emits `security.trust`.

### 6.4 Events (`ferrum::Value::Map`; ints int64)
- `security.trust` → `{state:int}` (0 Locked / 1 Unlocked)
- `security.challenge` → `{token:int, action:str, ttlMs:int}`
- `security.committed` → `{action:str}`  · `security.rejected` → `{reason:int}`
- `security.config` → `{locked:bool}`    · `security.sealed` → `{count:int}`

---

## 7. Testing strategy

- **Bus backbone:** T3+Confirmed runs; T3+Local/External → 202; External≥T2 → 403; Confirmed≥T2 runs;
  **all existing Phase-0/mesh/armory/wellness gate tests still green** (regression guard).
- **TrustMachine:** present→Unlocked; removal→Locked + zeroize; event on each transition.
- **Broker:** request needs Unlocked; confirm within window commits; bad token/expired/not-armed/
  non-physical/Locked each reject with the right reason; one-at-a-time; `pending()` exposed on commit.
- **ConfigLock:** seal is one-way (no software unseal); `clearAtBoot(true)` clears, `(false)` refused.
- **SealedLog:** append increments count; `ISealer` has no open(); exportBlob round-trips the sealed
  bytes but there is NO on-device plaintext recovery path; device holds only the public key.
- **SecurityService (keystone end-to-end):** register a T3 test action (and model the real
  `armory.self_test`/`wellness.export` shape); `security.request` → `security.confirm` (Local) within
  the window → the T3 action **actually executes** (observable side effect); an External confirm, a
  timeout, or a Locked trust state → it **never executes**. Also: `config.clear` (T3) runs only via
  the latch.
- **Invariants:** no transport can set `Source::Confirmed`; a received frame can't confirm; the three
  historical seams still return 202 without the latch.
- **UI model:** builds the view from the real `security.*` payloads.

**Gate:** `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest` all green (Phase-0 + mesh +
armory + wellness + security); `totem_sim` builds and runs.

---

## 8. Deferred (explicit)

| Deferred | Why | Where |
|---|---|---|
| Real X25519/age STREAM crypto (the real `ISealer`) | needs a vetted permissive crypto lib + hardware RNG | crypto/hardware phase (seam is here) |
| Duress PIN/chord wipe (§6.4) | irreversible, safety-critical, sensitive | its own spec |
| OTA dual-slot / signed images / anti-rollback / secure-boot (§6.5) | large; hardware + flashing | updates spec / hardware phase |
| Open-export file formats (§6.6) | companion-side | web-companion spec |
| Wiring every service's config-mutating command behind `config.sealed` | cross-cutting; incremental | per-feature follow-ups (query + events are here) |
| Real PPG/EDA on-wrist liveness | needs sensors | hardware phase (the `security.wrist` signal is the seam) |

---

## 9. Interfaces this spec commits to

- `ferrum::Source::Confirmed` + the T3-Confirmed gate rule (the latch's execution path).
- `TrustMachine` (onWrist/state/zeroize), `ConfirmationBroker` (request/confirm/tick/pending,
  `kWindowMs`), `ConfigLock` (seal/clearAtBoot/locked), `ISealer`/`SealedLog` (append/count/export, no
  decrypt).
- `SecurityService(…)` — commands §6.3, events §6.4, the confirmed-re-dispatch path.
- `security.*` event Map shapes §6.4. The crown-hold latch is how `armory.self_test` /
  `mesh.identity.reset` / `wellness.export` / `config.clear` finally execute.
