# TOTEM Security-Vault — Trust, Latch & Seal Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to
> implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the simulator slice of TOTEM's security backbone — the Ferrum 2-phase-commit
crown-hold latch, the on-wrist trust state machine, the OUI-Spy config-lock, and an append-only
sealed log — turning the parked T3 `202` seams into real, physically-authorized execution.

**Architecture:** A new `ferrum::Source::Confirmed` + one bus gate rule is the execution path; a
`ConfirmationBroker` mints a timed challenge that only a Local crown-hold can commit, after which
`SecurityService` re-dispatches the pending action as `Confirmed`. A `TrustMachine` locks/zeroizes on
removal; a `ConfigLock` is a one-way seal; a `SealedLog` appends owner-public-key-sealed records the
device can never read back.

**Tech Stack:** C++20, host build (no ESP-IDF), standard library only in `totem_core`; LVGL/SDL2 only
in `totem_ui`/`main_sim`. GoogleTest. Builds on Phase 0 (`ferrum::Bus`/`Command`/`Tier`/`Source`,
`Service`, `hal::IBoard`/`IHaptics`, `tokens.hpp`) and the mesh/armory/wellness service precedents.

**Spec:** `docs/firmware-security-vault-spec.md`

## Global Constraints

- C++20, host build, no ESP-IDF. Namespaces: `totem::security` (core), `totem` (service), `totem::ui`.
  Reuse `ferrum::*` + Phase-0 `totem::hal::*`. `totem_core` stays LVGL-free (core + `security_service.*`
  + `security_screen_model.*` no LVGL; LVGL only in `security_screen_lvgl.*` + `main_sim.cpp`).
- Services never call each other directly — only via `ferrum::Bus`. Time is injected (`now_ms`); never
  sleep / read a wall clock in logic under test.
- **The bus change must not weaken any existing rule.** `Source::Confirmed` only ADDS a T3-execution
  path; External≥T2→403 and T3-from-Local/External→202 stay exactly as they are. Default `Source`
  stays `External` (fail-closed).
- **`Confirmed` is un-forgeable by transports:** only `SecurityService` constructs a `Confirmed`
  command, and only after a Local physical confirm of an armed, unexpired challenge.
- **No real crypto claims:** `SimSealer` is a documented NON-crypto stand-in; `ISealer`/`SealedLog`
  expose no decrypt/open. The device holds only the owner PUBLIC key.
- Full gate (from firmware/): `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest
  --test-dir build --output-on-failure` (Phase-0 + mesh + armory + wellness + security all green);
  `totem_sim` builds. Build dir `firmware/build`; `git add` new files before commit.

## Review Focus

- **Bus gate regression** → adding `Source::Confirmed` must leave every prior outcome unchanged; all
  existing Phase-0/mesh/armory/wellness gate + security-invariant tests still pass. *(Task 1.)*
- **`Confirmed` un-forgeable** → a T3 action executes only after the broker's Local physical confirm;
  an External or non-physical confirm, or a forged `Source::Confirmed` on an inbound command path,
  never commits. *(Tasks 3, 7.)*
- **Latch window / injected clock** → a confirm before arming, after `kWindowMs`, or with a wrong
  token is rejected with the right reason; expiry is clock-driven, no wall clock. *(Task 3.)*
- **Auto-lock zeroize** → watch removal transitions to `Locked` immediately and zeroizes session keys;
  subscribers (Armory) can abort on the `Locked` event. *(Tasks 2, 6.)*
- **No on-device decrypt / one-way seal** → `SealedLog` has no plaintext-recovery path and the device
  holds no private key; `ConfigLock::seal()` cannot be undone by software. *(Tasks 4, 5.)*

---

### Task 1: Bus backbone — `Source::Confirmed` + the T3-commit gate rule

**Files:** Modify `firmware/core/bus/command.hpp` (add enum value + comment), `firmware/core/bus/bus.cpp`
(gate), `firmware/core/bus/bus.hpp` (doc the rule); Test `firmware/tests/bus/test_bus_confirmed.cpp`
(add to `totem_tests`).

**Interfaces:** `enum class Source : uint8_t { Local, External, Confirmed };` (append `Confirmed`;
default on `Command` stays `External`). `Bus::dispatch` gate becomes: 404 → effective=max → **if T3:
`Confirmed`→run else 202** → External&&≥T2→403 → run.

- [ ] **Step 1: Write failing tests** — `TEST(BusConfirmed, ConfirmedRunsTier3)`: register a T3 action
  with a side-effect handler; dispatch `{action, args, Tier::T3, nonce, Source::Confirmed}` → the
  handler RUNS (code 0, side effect observed). `TEST(BusConfirmed, LocalAndExternalTier3StillChallenge)`:
  same action from Local and from External → 202, handler NOT run. `TEST(BusConfirmed,
  ConfirmedPrivilegedRuns)`: a T2 action from Confirmed → runs (not 403). `TEST(BusConfirmed,
  ExternalPrivilegedStill403)`: T2 from External → 403.
- [ ] **Step 2: Run; verify fail** (from firmware/) `cmake -B build -DTOTEM_TESTS=ON && cmake --build
  build && ctest --test-dir build -R BusConfirmed`.
- [ ] **Step 3: Implement** the enum value + the one gate branch; update the bus.hpp dispatch comment.
  Run the EXISTING gate tests (test_bus_commands.cpp + the mesh/armory/wellness security tests) and
  confirm they are all still green — this is the regression guard.
- [ ] **Step 4: Run; verify pass** — `ctest --test-dir build -R "BusConfirmed|Command|Sec|Priv"`, then
  full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(security): ferrum Source::Confirmed + T3 commit gate rule"`

---

### Task 2: TrustMachine (on-wrist lock + zeroize)

**Files:** Create `firmware/core/security/trust_machine.{hpp,cpp}`; CMake (+core,+test); Test
`firmware/tests/security/test_trust_machine.cpp`.

**Interfaces:** `enum class Trust : uint8_t { Locked, Unlocked };` `class TrustMachine { void
onWrist(bool present, uint64_t now_ms); Trust state() const; bool zeroized() const; void
clearZeroizedFlag(); };` Start `Locked`. `present=true` → `Unlocked`. `present=false` from `Unlocked`
→ `Locked` immediately + set a `zeroized` flag and clear an internal session-key buffer (document the
sim zeroize). Idempotent on repeats.

- [ ] **Step 1: Failing tests** — `TEST(TrustMachine, WristPresentUnlocks)`; `TEST(TrustMachine,
  RemovalLocksAndZeroizes)` (Unlocked → onWrist(false) → Locked and `zeroized()`); `TEST(TrustMachine,
  StartsLocked)`; `TEST(TrustMachine, RepeatedPresentIdempotent)`.
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(security): TrustMachine on-wrist lock + zeroize"`

---

### Task 3: ConfirmationBroker (the 2-phase-commit latch)

**Files:** Create `firmware/core/security/confirmation.{hpp,cpp}`; CMake; Test
`firmware/tests/security/test_confirmation.cpp`. **Consume:** Task 2 (`Trust`), `ferrum::Value`.

**Interfaces:** `struct Challenge { uint32_t token; std::string action; ferrum::Value args; uint64_t
expiresAt; };` `enum class ConfirmResult { Committed, BadToken, Expired, NotArmed, NotPhysical,
Locked };` `class ConfirmationBroker { std::optional<uint32_t> request(const std::string& action,
const ferrum::Value& args, Trust, uint64_t now_ms); ConfirmResult confirm(uint32_t token, bool
isLocalPhysical, uint64_t now_ms); void tick(uint64_t now_ms); bool armed() const; uint64_t
remainingMs(uint64_t now_ms) const; const Challenge* pending() const; void clear(); static constexpr
uint64_t kWindowMs = 10000; };`

- [ ] **Step 1: Failing tests** — request needs `Trust::Unlocked` (Locked → nullopt, broker not armed);
  a valid token confirmed with `isLocalPhysical=true` within the window → `Committed` and `pending()`
  returns the challenge; `confirm` with a wrong token → `BadToken`; after `kWindowMs` (via `now_ms`) →
  `Expired`; `confirm` when not armed → `NotArmed`; `isLocalPhysical=false` → `NotPhysical` (never
  commits); a second `request` replaces the first (document) — one armed at a time. `tick` past the
  window clears `armed()`.
- [ ] **Step 2–4:** fail → implement (mint a token via an injected/seedable counter or a documented
  scheme — deterministic for tests; never claim cryptographic randomness) → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(security): ConfirmationBroker crown-hold 2-phase commit"`

---

### Task 4: ConfigLock (OUI-Spy one-way seal)

**Files:** Create `firmware/core/security/config_lock.{hpp,cpp}`; CMake; Test
`firmware/tests/security/test_config_lock.cpp`.

**Interfaces:** `class ConfigLock { void seal(); bool clearAtBoot(bool isLocalPhysical); bool locked()
const; };` Starts unlocked. `seal()` → `locked()` true forever (no software unseal). `clearAtBoot(true)`
→ clears (returns true); `clearAtBoot(false)` → refused (returns false, still locked).

- [ ] **Step 1: Failing tests** — `SealIsOneWay` (seal → locked; no method unseals); `ClearAtBootPhysical`
  (seal → clearAtBoot(true) → !locked); `ClearAtBootNonPhysicalRefused` (seal → clearAtBoot(false) →
  still locked, returns false); starts unlocked.
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(security): ConfigLock one-way seal + physical boot-clear"`

---

### Task 5: ISealer + SimSealer + SealedLog (append-only, no decrypt)

**Files:** Create `firmware/core/security/sealer.hpp`, `sim_sealer.{hpp,cpp}`, `sealed_log.{hpp,cpp}`;
CMake; Test `firmware/tests/security/test_sealed_log.cpp`.

**Interfaces:** `struct SealedRecord { std::vector<uint8_t> blob; };` `struct ISealer { virtual
SealedRecord seal(const std::vector<uint8_t>& ownerPubKey, const std::vector<uint8_t>& plaintext) = 0;
virtual ~ISealer() = default; };` (**no open/decrypt**). `class SimSealer : public ISealer` — a
**documented NON-crypto stand-in** (comment it loudly: length-prefix + a labeled transform; NOT
secure). `class SealedLog { SealedLog(ISealer&, std::vector<uint8_t> ownerPubKey); void append(const
std::vector<uint8_t>& plaintext); size_t count() const; std::vector<uint8_t> exportBlob() const; };`
(device stores only the public key; no plaintext retained, no decrypt path).

- [ ] **Step 1: Failing tests** — `AppendIncrementsCount`; `ExportConcatenatesSealedRecords` (export
  size grows with appends; it is the sealed bytes, not plaintext); `NoDecryptPathExists` (a compile/
  design assertion: `ISealer` has no open(); `SealedLog` exposes no plaintext getter — assert via the
  public API shape, e.g. that exportBlob of a known plaintext does NOT contain the raw plaintext for a
  non-trivial key, documenting the stand-in's limits). Keep this test honest about it being a stand-in.
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(security): ISealer + SimSealer stand-in + append-only SealedLog"`

---

### Task 6: SecurityService — trust wiring, seal-log, config-lock commands

**Files:** Create `firmware/core/services/security_service.{hpp,cpp}`; CMake (+core,+test); Test
`firmware/tests/services/test_security_service.cpp`. **Consume:** Phase-0 `Service`/`ServiceContext`/
`IHaptics`, `boards/sim/sim_board.*`, Tasks 1–5. Read `core/services/armory_service.cpp` for the
Service/publish/haptic/arg-decode pattern and MATCH it.

**Interfaces:** `class totem::SecurityService : public Service`, default-constructed; `name()=="security"`.
`start(ctx)` owns TrustMachine + ConfirmationBroker + ConfigLock + SealedLog (SimSealer + a fixed sim
owner pubkey) and registers: `security.wrist {present:bool}` (T1 → TrustMachine + `security.trust`),
`security.seal_log {data:bytes}` (T1 → append + `security.sealed {count}`), `config.seal {}` (T2 →
ConfigLock.seal + `security.config {locked:true}`), and a query/event for config state. On a
`Locked` transition, zeroize + emit `security.trust {0}`. (The latch command surface is Task 7.)

- [ ] **Step 1: Failing tests** — `WristTogglesTrustEvents` (security.wrist present/absent → security.trust
  1/0; removal path zeroizes); `SealLogAppendsAndEmitsCount`; `ConfigSealIsT2AndEmits` (config.seal T2
  Local → locked event; External config.seal → 403).
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(security): SecurityService trust + seal-log + config-lock"`

---

### Task 7: SecurityService — the latch command surface + keystone end-to-end + invariants

**Files:** Modify `firmware/core/services/security_service.{hpp,cpp}`; Test
`firmware/tests/services/test_security_latch.cpp`. **Consume:** Task 6 + the bus `Source::Confirmed`.

**Interfaces:** register `security.request {action:str, args:map}` (T1 → broker.request needs Unlocked
→ `security.challenge {token, action, ttlMs}`), `security.confirm {token:int}` (T1, **Local only** —
an External-source confirm → `security.rejected {not_physical}`; on `Committed`, RE-DISPATCH the
pending action via the bus as `Source::Confirmed`, then `security.committed {action}`; else
`security.rejected {reason}`), `security.cancel {}` (T1 → broker.clear). `tick(now_ms)` expires the
challenge (emit `security.rejected {expired}`). `config.clear {}` registered at **T3** (so it runs
only via the latch → Confirmed).

- [ ] **Step 1: Failing tests** (KEYSTONE) — register a T3 test action with an observable side effect
  (and model `wellness.export`/`armory.self_test` shape). `TEST(SecurityLatch, RequestThenLocalConfirmExecutesT3)`:
  security.wrist present; security.request {testAction}; security.confirm {token} as Source::Local
  within the window → the T3 action EXECUTED (side effect seen) and `security.committed` emitted.
  `TEST(SecurityLatch, ExternalConfirmNeverExecutes)`: same up to confirm, but confirm as
  Source::External → rejected {not_physical}, action NOT executed. `TEST(SecurityLatch,
  TimeoutNeverExecutes)`: request, then tick past kWindowMs, then confirm → rejected {expired}, not
  executed. `TEST(SecurityLatch, LockedCannotArm)`: wrist absent → security.request → no challenge.
  `TEST(SecurityLatch, ConfigClearRunsOnlyViaLatch)`: config.clear dispatched directly (T3) → 202; via
  request+Local confirm → executes (config-lock cleared). `TEST(SecurityLatch, HistoricalSeamsStill202)`:
  a direct T3 dispatch of the test action (no latch) → 202.
- [ ] **Step 2–4:** fail → implement the request/confirm/cancel handlers + the Confirmed re-dispatch →
  pass + full suite. Confirm no inbound path can set `Source::Confirmed`.
- [ ] **Step 5: Commit** — `git commit -m "feat(security): latch command surface + confirmed re-dispatch (keystone)"`

---

### Task 8: Sim UI — security screen + wiring

**Files:** Create `firmware/core/ui/security_screen_model.{hpp,cpp}` (LVGL-free, totem_core),
`security_screen_lvgl.{hpp,cpp}` (totem_ui); modify `app/main_sim.cpp`, `firmware/CMakeLists.txt`,
`firmware/tests/CMakeLists.txt`, `firmware/README.md`; Test `firmware/tests/ui/test_security_screen_model.cpp`.
**Consume:** `security.*` events (Tasks 6–7 — read `security_service.cpp` for exact shapes), `SecurityService`.
Follow `armory_screen_model.*` precedent + `tokens.hpp` (brass; `kWarn` for a Locked/expired alert).

**Interfaces:** `struct SecurityView { int trust; bool challengeArmed; int ttlMs; std::string
challengeAction; bool configLocked; int sealedCount; std::string lastResult; };` `class
SecurityScreenModel { void onEvent(const ferrum::Event&); const SecurityView& view() const; };` folding
`security.trust/.challenge/.committed/.rejected/.config/.sealed`.

- [ ] **Step 1: Failing test** (model only, NO LVGL) — publish `security.trust {1}` + `security.challenge
  {token, "wellness.export", ttlMs}` using the SAME shapes the service emits → assert `view().trust==1`,
  `view().challengeArmed`, `view().challengeAction=="wellness.export"`.
- [ ] **Step 2: Run; verify fail** — `ctest --test-dir build -R SecurityScreenModel`.
- [ ] **Step 3: Implement** the model (match exact Map keys), `SecurityScreenLvgl` (lock glyph +
  trust state; an armed-challenge countdown + "hold crown to confirm"; config-lock indicator; sealed
  count), and wire `main_sim`: construct + register + tick `SecurityService`; demo keys — toggle wrist
  (lock/unlock), request a demo T3 action, confirm (crown-hold), seal config, append a sealed record;
  extend the `t` screen-cycle to include security. Keep model + test LVGL-free. README updated.
- [ ] **Step 4:** tests pass, full suite, then build `totem_sim` headless under `SDL_VIDEODRIVER=dummy`
  (clean start/exit; note visual not eyeballed).
- [ ] **Step 5: Commit** — `git commit -m "feat(security): sim security screen + demo keys + wiring"`

---

## Interface summary (consistency check)

- `ferrum::Source::Confirmed` + the T3-Confirmed gate (Task 1) — the execution path everything else needs.
- `TrustMachine` (Task 2) → consumed by broker gating (Task 3) + service lock/zeroize (Task 6).
- `ConfirmationBroker` (Task 3) → driven by the service latch surface (Task 7).
- `ConfigLock` (Task 4), `ISealer`/`SealedLog` (Task 5) → owned by the service (Task 6).
- `security.*` event shapes (Tasks 6–7) → consumed by the UI model (Task 8).
- Keystone: `security.request` → Local `security.confirm` → `Source::Confirmed` re-dispatch is how
  `armory.self_test` / `mesh.identity.reset` / `wellness.export` / `config.clear` finally execute.
