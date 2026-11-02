# TOTEM Armory — Detection Core Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to
> implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the simulator slice of TOTEM's Armory — a passive RF detector whose six
toggleable submodes (mirroring OUI-Spy) identify surveillance/tracking/drone hardware, all TDD'd
on the desktop behind a fake scan source.

**Architecture:** One `IScanSource` HAL seam emits `Observation`s (BLE adv + Wi-Fi frame); a seed
`SignatureDb` + user `Watchlist` share one matcher; six `IDetectorSubmode` engines consume
observations; a `ScanScheduler` time-slices the single radio across bands; `ArmoryService` toggles
submodes (individually / all-at-once), routes observations, emits `armory.*` events, and drives
haptics. Passive-only — the scan seam has no TX; active self-test is a deferred T3 command seam.

**Tech Stack:** C++20, host build (no ESP-IDF), standard library only for `totem_core`; LVGL/SDL2
only in `totem_ui`/`main_sim`. GoogleTest. Builds on Phase 0 (`ferrum::Bus`, `Service`,
`hal::IBoard`/`IHaptics`, `totem::ui::tokens`) and reuses the mesh precedents.

**Spec:** `docs/firmware-armory-spec.md`

## Global Constraints

- C++20, host build, no ESP-IDF headers. Namespaces: `totem::armory` (core), `totem` (service),
  `totem::ui` (screen). Reuse `ferrum::*` and Phase-0 `totem::hal::*`.
- `totem_core` stays **LVGL-free**: armory core + `armory_service.*` + `armory_screen_model.*` must
  not include any LVGL header. LVGL lives only in `armory_screen_lvgl.*` and `main_sim.cpp`.
- Services never call each other directly — only via `ferrum::Bus`.
- **Passivity is structural:** `IScanSource` exposes only `poll` + `setActiveBands`. No transmit
  method anywhere in this slice.
- `Mac = std::array<uint8_t,6>`; `Band` is a bitmask (`Ble=1`, `Wifi24=2`); event ints are `int64`,
  Mac encoded as a 6-byte byte-string in event Maps.
- Time is injected (`now_ms` args / `board.clock()`); never sleep or read the wall clock in logic
  under test.
- Full gate must pass: `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest --test-dir
  build --output-on-failure` (Phase-0 + mesh + armory all green); `totem_sim` builds and runs.

## Review Focus

- **Truncated/malformed ODID & Wi-Fi vendor-IE bytes** → the ODID parser and FlockWatch must
  bounds-check and never read past the buffer; garbage is ignored, not crashed. *(Task 6 fuzz;
  Task 5 bounds.)*
- **Band-routing correctness** → an observation reaches only enabled submodes whose `bands()`
  include its band; during a BLE dwell, Wi-Fi submodes receive nothing. *(Task 9 scheduler; Task 10
  routing.)*
- **Received-RF → privileged-command injection** → no path from `onObservation` to `Bus::dispatch`;
  a crafted adv name/payload produces only detections/events. *(Task 11 invariant.)*
- **Haptic storm** → a flood of advertisements from one device buzzes once per *new* address, not
  per packet. *(Task 10.)*
- **External-source privileged command** → `armory.self_test` (T3) returns 202 and any armory
  command ≥ T2 from `Source::External` is refused (403); the active-TX capability never executes.
  *(Task 11.)*

---

### Task 1: Observation vocabulary + scan seam + SimScanSource

**Files:**
- Create: `firmware/core/armory/observation.hpp`, `firmware/core/armory/scan_source.hpp`,
  `firmware/core/armory/sim_scan_source.{hpp,cpp}`
- Modify: `firmware/CMakeLists.txt` (add armory sources to `totem_core`),
  `firmware/tests/CMakeLists.txt` (add `firmware/tests/armory/`)
- Test: `firmware/tests/armory/test_sim_scan_source.cpp`

**Interfaces:**
- Produces: `totem::armory::{Mac, Band, BleAdv, WifiType, WifiFrame, Observation}` exactly as spec
  §3.1. `struct IScanSource { virtual void poll(std::vector<Observation>& out)=0; virtual void
  setActiveBands(uint8_t mask)=0; virtual ~IScanSource()=default; };` (NO transmit).
  `class SimScanSource : public IScanSource` with `void injectBle(const BleAdv&, uint64_t t_ms)`,
  `void injectWifi(const WifiFrame&, uint64_t t_ms)`, and the active-band gate.

- [ ] **Step 1: Write the failing test** — `TEST(SimScanSource, DeliversOnlyActiveBandObservations)`:
  construct `SimScanSource`; `setActiveBands(Band::Ble)`; inject one BLE adv and one Wi-Fi frame;
  `poll` → vector has exactly the BLE observation. Then `setActiveBands(Band::Ble|Band::Wifi24)`,
  inject one of each, `poll` → both. Assert `poll` drains (a second `poll` returns empty).
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R SimScanSource`. Expected: FAIL.
- [ ] **Step 3: Implement** the headers (value types; `Band` as `uint8_t` bitmask) and
  `SimScanSource` (a pending queue; `inject*` push `Observation{band,t_ms,data}`; `poll` moves out
  only observations whose band is in the active mask, leaving the rest queued; `setActiveBands`
  stores the mask). Wire CMake: create a `totem_armory`-style set of sources compiled into
  `totem_core` and a `firmware/tests/armory/` test added to `totem_tests`.
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R SimScanSource`, then full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): observation vocabulary + scan seam + SimScanSource"`

---

### Task 2: SignatureDb + seed database + matcher

**Files:**
- Create: `firmware/core/armory/signature.hpp`, `firmware/core/armory/signature_db.{hpp,cpp}`
- Test: `firmware/tests/armory/test_signature_db.cpp`

**Interfaces:**
- Consumes: Task 1 (`BleAdv`, `WifiFrame`, `Mac`).
- Produces: `totem::armory::{Category, Signature, Match}` as spec §3.2.
  `class SignatureDb { std::optional<Match> match(const BleAdv&) const; std::optional<Match>
  match(const WifiFrame&) const; void add(Signature); static SignatureDb seeded(); };`
  A private/internal matcher applies, in order: OUI prefix (BLE `addr` / Wi-Fi `addr2` then `addr1`)
  → companyId → serviceUuid → name-substring (case-insensitive); first hit returns `{vendor,category}`.

- [ ] **Step 1: Write the failing tests** —
  `TEST(SignatureDb, MatchesEachFieldAndMisses)`: build a `SignatureDb` with one signature
  (vendor "DJI", Drone, OUI `{0x60,0x60,0x1F}`, companyId `0x1234`, uuid `0xFDAA`, name "mavic");
  assert a BLE adv matches by **each** field independently, and an adv matching none returns
  `nullopt`; assert name match is case-insensitive ("Mavic"). 
  `TEST(SignatureDb, SeededContainsResearchVendors)`: `SignatureDb::seeded()` matches a DJI OUI, a
  Flock entry, and an **Axon** adv carrying company-id `0x034D` / service-UUID `0xFC81` → Bodycam.
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R SignatureDb`. Expected: FAIL.
- [ ] **Step 3: Implement** `signature.hpp` and `signature_db.cpp`. The matcher is one internal
  helper used by both `match` overloads (define the field checks once). `seeded()` compiles in the
  OUI-Spy DB: Ring(Camera), Axon(Bodycam; OUI `00:25:DF`, companyId `0x034D`, uuids
  `0xFC81/0xFE6B/0xFE6C`), Flock(Camera), DJI/Parrot/Skydio(Drone), Meta(Glasses). Empty match
  fields must be skipped safely (no crash on empty name/mfr).
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R SignatureDb`, then full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): SignatureDb + seed database + matcher"`

---

### Task 3: Watchlist (user entries, shared matcher)

**Files:**
- Create: `firmware/core/armory/watchlist.{hpp,cpp}`
- Modify: `firmware/core/armory/signature_db.*` ONLY IF extracting the shared matcher into a
  reusable free function `matchFields(...)` (see below)
- Test: `firmware/tests/armory/test_watchlist.cpp`

**Interfaces:**
- Consumes: Task 1 (`BleAdv`), Task 2 (the field-matching helper).
- Produces: `struct WatchEntry { std::optional<std::array<uint8_t,3>> oui; std::optional<Mac> mac;
  std::optional<std::string> name; std::optional<uint16_t> uuid; std::optional<uint16_t> companyId;
  std::string tag; };` and `class Watchlist { void add(WatchEntry); std::optional<std::string>
  matches(const BleAdv&) const; };` (returns the matching entry's `tag`).
- **Shared matcher:** factor the per-field predicates Task 2 defined into a free function/helper
  (e.g. `bool ouiHits(const Mac&, const std::array<uint8_t,3>&)`, name-substring, etc.) that BOTH
  `SignatureDb` and `Watchlist` call, so the five match types behave identically. Do not duplicate
  the predicate logic.

- [ ] **Step 1: Write the failing test** — `TEST(Watchlist, MatchesByEachFieldReturnsTag)`: add a
  `WatchEntry{oui=.., tag="my-tracker"}`, a full-MAC entry, a name entry, a uuid entry, a companyId
  entry; assert each matches a corresponding adv and returns the right tag; a non-matching adv →
  `nullopt`. Add `TEST(Watchlist, SharesMatcherWithSignatureDb)` asserting the same adv+field that
  a `Signature` matches is also matched by an equivalent `WatchEntry` (parity).
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R Watchlist`. Expected: FAIL.
- [ ] **Step 3: Implement** `watchlist.*`, reusing the extracted field predicates. First populated
  field that hits wins; empty optionals are skipped.
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R Watchlist`, then full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): user Watchlist on the shared matcher"`

---

### Task 4: Submode seam + Watchlist & BleSurvey submodes

**Files:**
- Create: `firmware/core/armory/detection.hpp`, `firmware/core/armory/submode.hpp`,
  `firmware/core/armory/submodes/watchlist_submode.{hpp,cpp}`,
  `firmware/core/armory/submodes/blesurvey_submode.{hpp,cpp}`
- Test: `firmware/tests/armory/test_submode_ble.cpp`

**Interfaces:**
- Consumes: Tasks 1–3.
- Produces: `totem::armory::{Submode, Detection, Proximity, DetectSink, IDetectorSubmode}` as spec
  §4.1. `WatchlistSubmode(const SignatureDb&, const Watchlist&)` and `BleSurveySubmode(const
  SignatureDb&)`, both `: public IDetectorSubmode`, `bands()==Band::Ble`.

- [ ] **Step 1: Write the failing tests** — a tiny recording `DetectSink` (collects detections +
  proximities). `TEST(WatchlistSubmode, EmitsDetectionOnMatchAndDedupes)`: feed two BLE
  observations from the same DJI addr → exactly ONE detection, `hits==2`, `lastSeen` advanced,
  `label` names the vendor; a non-matching adv → no detection.
  `TEST(BleSurveySubmode, LogsEveryAdvVendorWhenKnown)`: feed a known (DJI) and an unknown adv →
  two detections; the unknown's label is `"unknown"`.
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R Submode`. Expected: FAIL.
- [ ] **Step 3: Implement** the seam headers and both submodes. Keep a per-`addr` table
  (first/last seen, hits). `onObservation` ignores non-BLE observations (defensive; the scheduler
  already gates). `tick` may expire stale entries (optional; document if used).
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R Submode`, then full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): submode seam + Watchlist & BleSurvey submodes"`

---

### Task 5: FlockWatch submode (Wi-Fi)

**Files:**
- Create: `firmware/core/armory/submodes/flockwatch_submode.{hpp,cpp}`
- Test: `firmware/tests/armory/test_flockwatch.cpp`

**Interfaces:**
- Consumes: Tasks 1–2, Task 4 (`IDetectorSubmode`, `DetectSink`). `FlockWatchSubmode(const
  SignatureDb&)`, `bands()==Band::Wifi24`.

- [ ] **Step 1: Write the failing tests** — `TEST(FlockWatch, MatchesFlockByAddrOuiOrProbe)`: a
  `WifiFrame` whose `addr2` OUI is the Flock OUI → one detection (Camera); a probe-request whose
  SSID bytes carry the Flock/DeFlock wildcard signature → detection; an unrelated Wi-Fi frame → no
  detection. `TEST(FlockWatch, TruncatedSsidDoesNotOverread)`: a probe with a 1-byte SSID → no
  crash, no false match.
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R FlockWatch`. Expected: FAIL.
- [ ] **Step 3: Implement** matching addr1/addr2 OUI via `SignatureDb` (Flock signature) plus a
  bounds-checked probe-SSID signature check (document the wildcard bytes used in the sim). Ignore
  non-Wi-Fi observations.
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R FlockWatch`, then full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): FlockWatch Wi-Fi camera submode"`

---

### Task 6: DroneWatch submode + Open Drone ID parser (fuzz-safe)

**Files:**
- Create: `firmware/core/armory/odid.{hpp,cpp}`,
  `firmware/core/armory/submodes/dronewatch_submode.{hpp,cpp}`
- Test: `firmware/tests/armory/test_odid.cpp`, `firmware/tests/armory/test_dronewatch.cpp`

**Interfaces:**
- Consumes: Tasks 1, 4. `DroneWatchSubmode()`, `bands()==(Band::Ble|Band::Wifi24)`.
- Produces: `struct OdidBasicId { std::string serial; };`, `struct OdidLocation { int32_t lat_e7,
  lon_e7; };`, `struct OdidMessage { std::optional<OdidBasicId> basic; std::optional<OdidLocation>
  loc; };` and `std::optional<OdidMessage> parseOdid(const std::vector<uint8_t>& payload);`
  **Simulator wire format (documented subset of ASTM F3411):** a message pack is a sequence of
  25-byte messages; byte 0 high nibble = message type (`0x0` Basic ID, `0x1` Location). Basic ID
  carries a 20-byte UAS-ID serial at offset 1 (ASCII, NUL-padded). Location carries `lat_e7`,
  `lon_e7` as little-endian `int32` at offsets 1 and 5. `parseOdid` bounds-checks every read.

- [ ] **Step 1: Write the failing tests** —
  `TEST(Odid, ParsesBasicIdAndLocation)`: craft a pack with a Basic-ID (serial "1581F..") + a
  Location (known lat/lon) → `parseOdid` returns both with correct values.
  `TEST(Odid, EveryPrefixNeverOverreads)`: take a valid pack and call `parseOdid` on **every**
  prefix length 0..N → never crashes; returns `nullopt` or a partial message, never reads OOB.
  `TEST(DroneWatch, EmitsDetectionWithSerialAndLocation)`: a `BleAdv` whose `mfrData` is a valid
  ODID pack → one detection, `label` contains the serial; a Wi-Fi beacon whose `vendorIe` is a
  valid pack → detection; a malformed payload → no detection.
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R "Odid|DroneWatch"`. Expected: FAIL.
- [ ] **Step 3: Implement** `parseOdid` (strict bounds checks; unknown message types skipped) and
  `DroneWatchSubmode` (pull `mfrData` from BLE or `vendorIe` from Wi-Fi, parse, emit a
  `Detection{category=Drone, label=serial(+lat/lon when present)}`). De-dupe per addr like Task 4.
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R "Odid|DroneWatch"`, full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): DroneWatch + fuzz-safe Open Drone ID parser"`

---

### Task 7: Foxhunter submode (RSSI proximity)

**Files:**
- Create: `firmware/core/armory/submodes/foxhunter_submode.{hpp,cpp}`
- Test: `firmware/tests/armory/test_foxhunter.cpp`

**Interfaces:**
- Consumes: Tasks 1, 4. `FoxhunterSubmode()` with `void lock(const Mac&)`; `bands()==Band::Ble`.
  Emits only `Proximity` (no generic `Detection`).

- [ ] **Step 1: Write the failing tests** — `TEST(Foxhunter, LockedTargetEmitsProximityRssiToCloseness)`:
  `lock(target)`; feed an adv from target at rssi −90 then −50 → two `Proximity` events whose
  `closeness` is **monotonically higher** for the stronger signal; feed an adv from a *different*
  addr → no proximity. `TEST(Foxhunter, NoLockNoOutput)`: no `lock` → feeding any adv emits nothing.
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R Foxhunter`. Expected: FAIL.
- [ ] **Step 3: Implement** the RSSI→closeness map (document the mapping, e.g. clamp −100..−40 dBm
  → 0..255). Only advs from the locked addr produce output.
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R Foxhunter`, then full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): Foxhunter RSSI-proximity submode"`

---

### Task 8: Sentinel submode (headless Axon detector)

**Files:**
- Create: `firmware/core/armory/submodes/sentinel_submode.{hpp,cpp}`
- Test: `firmware/tests/armory/test_sentinel.cpp`

**Interfaces:**
- Consumes: Tasks 1–2, 4. `SentinelSubmode(const SignatureDb&)`; `bands()==Band::Ble`. On an Axon
  match emits BOTH a `Detection{Bodycam}` and a `Proximity` (so the service can sound the distinct
  AXEOFF cadence). No watchlist/UI dependency.

- [ ] **Step 1: Write the failing tests** — `TEST(Sentinel, AxonAdvEmitsDetectionAndProximity)`:
  an Axon adv (companyId `0x034D` / service-UUID `0xFC81` / OUI `00:25:DF`) → one `Detection`
  (Bodycam) AND one `Proximity`; a non-Axon adv → nothing.
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R Sentinel`. Expected: FAIL.
- [ ] **Step 3: Implement** — match the Axon signature only (via `SignatureDb`), emit detection +
  proximity (closeness from RSSI, reuse Task 7's mapping or a shared helper).
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R Sentinel`, then full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): Sentinel headless Axon submode"`

---

### Task 9: ScanScheduler (single-radio band time-slicing)

**Files:**
- Create: `firmware/core/armory/scan_scheduler.{hpp,cpp}`
- Test: `firmware/tests/armory/test_scan_scheduler.cpp`

**Interfaces:**
- Consumes: Task 1 (`Band`). Produces: `class ScanScheduler { void setNeededBands(uint8_t mask);
  Band step(uint64_t now_ms); uint8_t activeMask() const; static constexpr uint32_t kDwellMs=300; };`
  One band needed → pinned. Both → round-robin switching every `kDwellMs`.

- [ ] **Step 1: Write the failing tests** — `TEST(ScanScheduler, OneBandPinned)`:
  `setNeededBands(Band::Ble)`; `step` at several times → always `Band::Ble`, `activeMask()` is BLE.
  `TEST(ScanScheduler, BothBandsRoundRobinOnDwell)`: `setNeededBands(Ble|Wifi24)`; `step(0)` picks
  one band; `step` within `kDwellMs` stays; `step` past `kDwellMs` switches to the other; over
  several dwells both bands are visited. `TEST(ScanScheduler, NoBandsNeeded)`: empty mask → a
  defined idle result (document: `activeMask()==0`).
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R ScanScheduler`. Expected: FAIL.
- [ ] **Step 3: Implement** the dwell/round-robin using the injected `now_ms` (no wall clock).
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R ScanScheduler`, full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): ScanScheduler single-radio band time-slicing"`

---

### Task 10: ArmoryService — routing, toggles, events, haptics

**Files:**
- Create: `firmware/core/services/armory_service.{hpp,cpp}`
- Test: `firmware/tests/services/test_armory_service.cpp`

**Interfaces:**
- Consumes: Phase-0 `Service`/`ServiceContext`/`IHaptics`, Tasks 1–9. Produces: `class
  totem::ArmoryService : public Service`, constructed `ArmoryService(armory::IScanSource&,
  armory::SignatureDb&, armory::Watchlist&)`; `name()=="armory"`. On `start(ctx)`: store bus+board,
  build the six submode engines, scheduler disabled (no submodes enabled). Methods:
  `enable(Submode)/disable(Submode)/enableAll()/disableAll()` and `tick(uint64_t now_ms)`.
  Implements `armory::DetectSink`.
- `tick`: `scheduler.setNeededBands(union of enabled submodes' bands)` → `scheduler.step(now)` →
  `scan.setActiveBands(mask)` → `scan.poll(buf)` → route each observation to every enabled submode
  whose `bands() & obs.band` → `submode.tick(now)`.
- Events (spec §5 shapes): `armory.detection`, `armory.proximity`, `armory.submode` (on toggle).
- Haptics: `onDetection` → one confirm buzz **per new addr** (throttle table), not per hit;
  `onProximity` → Geiger cadence whose interval shortens with `closeness`; Sentinel proximity uses
  a **distinct** effect id from Foxhunter (route by `Proximity.submode`).

- [ ] **Step 1: Write the failing tests** (recording bus subscriber + `SimBoard::lastHapticEffect()`):
  `TEST(ArmoryService, EnabledSubmodeRoutesAndEmitsDetection)`: build svc (bus, SimBoard, SimScanSource,
  seeded db, watchlist, start); `enable(Submode::Watchlist)`; inject a DJI adv; `tick(now)` →
  exactly one `armory.detection` event with the spec Map shape, and a haptic fired.
  `TEST(ArmoryService, HapticThrottledPerAddr)`: inject 5 advs from one addr across ticks → one
  confirm buzz, detection `hits==5`.
  `TEST(ArmoryService, EnableAllRoutesBothBands)`: `enableAll()`; inject a DJI BLE adv and a Flock
  Wi-Fi frame; tick across enough dwells that both bands are serviced → a detection for each.
  `TEST(ArmoryService, DisabledSubmodeProducesNothing)`: enable then disable → injected adv yields
  no event. `TEST(ArmoryService, SentinelCadenceDistinctFromFoxhunter)`: proximity from Sentinel vs
  Foxhunter → different haptic effect ids.
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R ArmoryService`. Expected: FAIL.
- [ ] **Step 3: Implement** the service, the `DetectSink`, the enabled-set + per-addr haptic
  throttle, and the tick pipeline. Emit `armory.submode` on every enable/disable. Document the
  Geiger interval formula and the two proximity effect ids.
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R ArmoryService`, full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): ArmoryService routing + toggles + events + haptics"`

---

### Task 11: ArmoryService — commands, tiers & security invariants

**Files:**
- Modify: `firmware/core/services/armory_service.{hpp,cpp}`
- Test: `firmware/tests/services/test_armory_service_security.cpp`

**Interfaces:**
- Extends Task 10. Registers bus command handlers in `start` (spec §6): `armory.enable`,
  `armory.disable`, `armory.enable_all`, `armory.disable_all` (all **T1**); `armory.watchlist.add`
  (T1); `armory.foxhunter.lock` (T1); `armory.self_test` (**T3**, trivial/guarded — never executes
  via dispatch). Command arg Maps use the same representations as the events (submode as int, Mac
  as 6-byte byte-string).

- [ ] **Step 1: Write the failing tests** —
  `TEST(ArmorySec, EnableCommandTogglesSubmode)`: dispatch `armory.enable {submode}` (T1, Local) →
  code 0, that submode now enabled (an injected adv then produces a detection).
  `TEST(ArmorySec, EnableAllCommand)`: `armory.enable_all {}` → all six enabled.
  `TEST(ArmorySec, FoxhunterLockCommand)`: `armory.foxhunter.lock {addr}` → a later adv from addr
  yields proximity.
  `TEST(ArmorySec, SelfTestIsTier3)`: dispatch `armory.self_test {}` (T3, External) → code **202**
  (challenge), NOT executed; no transmit occurs (there is no TX path).
  `TEST(ArmorySec, ExternalPrivilegedRefused)`: any armory command dispatched as `Source::External`
  at tier ≥ T2 → **403** (platform gate).
  `TEST(ArmorySec, ObservationNeverDispatches)`: inject an adv whose name is a command-looking
  string → only a detection/event results; no command is dispatched, no privileged state changes.
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R ArmorySec`. Expected: FAIL.
- [ ] **Step 3: Implement** the handlers (register in `start`), decode arg Maps, and the trivial
  guarded `armory.self_test` (relies on the T3 gate returning 202; keep the handler body inert).
  Confirm there is no `onObservation`→`dispatch` path.
- [ ] **Step 4: Run; verify it passes** — `ctest --test-dir build -R ArmorySec`, full suite.
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): command surface + tiers + security invariants"`

---

### Task 12: Sim UI — Armory screen (toggle strip + detection feed) + wiring

**Files:**
- Create: `firmware/core/ui/armory_screen_model.{hpp,cpp}` (LVGL-free, `totem_core`),
  `firmware/core/ui/armory_screen_lvgl.{hpp,cpp}` (`totem_ui`)
- Modify: `firmware/app/main_sim.cpp`, `firmware/tests/CMakeLists.txt`, `firmware/README.md`,
  the CMake `totem_ui` target
- Test: `firmware/tests/ui/test_armory_screen_model.cpp`

**Interfaces:**
- Consumes: `armory.*` bus events (Task 10), `ArmoryService`. Produces: `struct totem::ui::{
  SubmodeTile, DetectRow }` and `class ArmoryScreenModel { void onEvent(const ferrum::Event&);
  const std::array<SubmodeTile,6>& tiles() const; const std::vector<DetectRow>& rows() const; };`
  updated from `armory.detection`/`armory.proximity`/`armory.submode`. `ArmoryScreenLvgl` renders
  with Phase-0 tokens (enabled tile = brass; Camera/Bodycam detection = warn glyph) — NOT unit-tested.

- [ ] **Step 1: Write the failing test** (model only, NO LVGL) — `TEST(ArmoryScreenModel,
  BuildsTilesAndRowsFromBusEvents)`: publish an `armory.submode {Watchlist, enabled=true}` then an
  `armory.detection {DJI, Drone...}`, using the SAME `ferrum::Value::Map` shapes `ArmoryService`
  emits (read them from `armory_service.cpp`). Assert the Watchlist tile shows enabled and
  `rows().size()==1` with the DJI label and the Drone category.
- [ ] **Step 2: Run; verify it fails** — `ctest --test-dir build -R ArmoryScreenModel`. Expected: FAIL.
- [ ] **Step 3: Implement** `ArmoryScreenModel::onEvent` (map the three `armory.*` payloads — MATCH
  the exact Map shapes; tiles keyed by submode int, rows keyed by addr with most-recent-first).
  Then `ArmoryScreenLvgl` (tokens; brass for enabled tiles; warn glyph for surveillance categories;
  RSSI bar) and wire `main_sim.cpp`: construct `SimScanSource` + `SignatureDb::seeded()` +
  `Watchlist` + `ArmoryService`, register it, call `svc.tick(board.clock().now_ms())` each loop, add
  demo keys (inject DJI drone adv, inject Flock Wi-Fi frame, inject Axon adv, toggle a submode,
  enable-all, and cycle watch-face / mesh / armory screens). Update README keybindings.
- [ ] **Step 4: Run tests, then the sim** — `ctest --test-dir build -R ArmoryScreenModel` (PASS),
  full suite (PASS), build `./build/totem_sim`: inject keys → detection rows appear, toggle keys →
  tiles turn brass. (Headless: build+run under `SDL_VIDEODRIVER=dummy`; note visual not eyeballed.)
- [ ] **Step 5: Commit** — `git commit -am "feat(armory): sim Armory screen + demo keys + wiring"`

---

## Interface summary (consistency check)

- `Mac = std::array<uint8_t,6>`; `Band{Ble=1,Wifi24=2}` bitmask — Tasks 1–12.
- `Observation = {Band, uint64_t t_ms, variant<BleAdv,WifiFrame>}` — Task 1, consumed everywhere.
- Field predicates defined once (Task 2), reused by `Watchlist` (Task 3).
- `IDetectorSubmode{id,bands,onObservation,tick}` / `DetectSink{onDetection,onProximity}` — Task 4,
  implemented by Tasks 4–8, driven by Task 10.
- `armory.detection/.proximity/.submode` Map shapes — emitted Task 10, consumed Task 12.
- `armory.self_test` = T3 deferred active-TX seam — Task 11.
