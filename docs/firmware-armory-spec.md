# TOTEM Armory — Detection Core & Submodes (Feature Spec)

**Status:** approved · **Layer:** feature spec, builds on `docs/firmware-os-architecture-spec.md`
**Precedents:** mesh feature spec (`docs/firmware-mesh-comms-spec.md`) — same simulator-first,
service-on-the-bus, adapter-seam shape.

The Armory is TOTEM's **detector**: a passive RF situational-awareness mode that identifies the
surveillance, tracking, and drone hardware around you and warns you about it. Its submodes mirror
the open-source **OUI-Spy "UNIFIED BLUE"** toolset (XIAO ESP32-S3), re-homed onto TOTEM's single
radio as **toggleable detection submodes** that run individually or **all at once**.

> **This spec is the simulator slice of the detection core.** Everything is TDD'd on the desktop
> behind a fake scan source — no radio. The real BLE/Wi-Fi scan drivers, packet-capture export,
> and active self-test are explicitly deferred to later specs/hardware phases (§9). The platform
> spec already fixes the posture this spec implements: **Tier-0 passive detectors, always
> available, detect-and-warn only** (arch spec §7); active self-test is gated and out of scope here.

---

## 0. Why these submodes (research → design)

OUI-Spy ships a boot selector plus seven tools. Enumerated from its page, every tool but one is
passive detection, which is precisely TOTEM's Tier-0 posture:

| OUI-Spy tool | What it does | TOTEM submode | Radio domain |
|---|---|---|---|
| [1] Detector | BLE watchlist; match on OUI / MAC / name / service-UUID / company-ID against an OUI DB (Ring, Axon, Flock, DJI, Parrot, Skydio, Meta) | **Watchlist** | BLE |
| [2] Foxhunter | RSSI proximity tracker for one locked BLE target; buzzer speeds up as you close | **Foxhunter** | BLE |
| [3] Flock-You | Passive 2.4 GHz sniffer for Flock Safety cameras (addr1/addr2 OUI + probe signature) | **FlockWatch** | Wi-Fi 2.4 |
| [5] Sky Spy | FAA Remote ID / Open Drone ID (ASTM F3411) beacon capture: serial, operator, lat/lon, alt | **DroneWatch** | BLE + Wi-Fi |
| [6] BLE Sniff | Passive BLE advertising capture + vendor identify | **BleSurvey** | BLE |
| [7] AXEOFF | Headless, fully-passive Axon detector (body cams, Taser, Fleet); buzzer-only | **Sentinel** | BLE |
| [0] Boot sel. | Mode picker, AP config, config-lock | *(platform / security-vault, not a submode)* | — |
| [4] PCAP | Radiotap pcap export over USB-CDC | *(deferred, §9 — needs USB + storage)* | — |

**Key re-homing decisions:**
- **One radio, not a XIAO.** OUI-Spy runs each tool on its own boot of a dedicated board. TOTEM
  has a single radio shared with mesh, so submodes **time-slice** through a `ScanScheduler`
  (§4) rather than run on separate silicon. "All at once" means all enabled; the scheduler
  arbitrates. This is the arch spec's hardware-honesty rule (Wi-Fi 2.4 only; promiscuous RX is
  duty-cycled), enforced in firmware.
- **No third radio type.** Open Drone ID is broadcast *inside* BLE advertisements and Wi-Fi
  beacons/NAN. DroneWatch therefore parses ODID out of the **existing** `BleAdv`/`WifiFrame`
  observations — there is no separate "ODID radio." TOTEM has no nRF52, so connected-device
  pairing sniff (OUI-Spy's stated nRF52 need) is **out**; we hear **advertisements only**.
- **Passive, full stop.** No submode in this spec transmits. The scan seam has **no TX method**.
  Active self-test (identifying your *own* equipment by transmitting) is the arch spec's Tier-A,
  gated behind on-wrist liveness + crown-hold latch; it is a **T3 command seam only** here (§6).

---

## 1. Scope

**In scope (this spec):**
1. The scan seam `IScanSource` + `SimScanSource` (inject observations; honor the active-band mask).
2. The observation vocabulary: `BleAdv`, `WifiFrame` (ODID is parsed from these).
3. `SignatureDb` (seed DB + matcher) and a user `Watchlist` sharing one matcher.
4. Six detection submodes behind a common `IDetectorSubmode` seam.
5. `ScanScheduler` — single-radio band time-slicing.
6. `ArmoryService` — toggle submodes (individually / all-at-once), route observations, emit
   `armory.*` events, drive haptics, and expose the deferred active-self-test as a T3 seam.
7. Sim UI: Armory screen (submode toggle strip + live detection feed) wired into `main_sim`.

**Out of scope — deferred to later specs / hardware phases (§9):**
- Real BLE/Wi-Fi scan drivers and the radio HAL (Phase 1/2).
- PCAP / radiotap / LE-LL export over USB-CDC (needs USB + storage).
- Active self-test execution + the SecurityService on-wrist latch (arch spec §6.1).
- Signature-DB persistence/update, WiGLE GNSS logging, sub-GHz spectrum, Wi-Fi-deauth / ultrasonic
  / rogue-NFC alerts — all future submodes behind the same `IDetectorSubmode` seam.
- Config-locking "one-way seal" (security-vault spec).

---

## 2. Architecture & placement

Follows the platform three-layer split. New code lives under `firmware/core/armory/`
(LVGL-free, in `totem_core`), `firmware/core/services/armory_service.*`, and
`firmware/core/ui/armory_screen_*` (model in `totem_core`, LVGL in `totem_ui`).

```
app/main_sim.cpp ── constructs SimScanSource + SignatureDb + ArmoryService, registers it,
                    ticks it each loop, demo keys inject observations / toggle submodes
        │ (bus only)
core/services/armory_service.*  ── Service; owns scheduler + submode engines; routes
        │                          observations; emits armory.* ; drives haptics (board)
core/armory/
   scan_source.hpp        IScanSource (poll + setActiveBands)      [HAL seam, no TX]
   sim_scan_source.*      test/sim adapter: inject + band-mask gate
   observation.hpp        Band, Mac, BleAdv, WifiFrame, Observation
   signature.hpp          Signature, Category
   signature_db.*         seed DB + match(BleAdv)/match(WifiFrame)
   watchlist.*            user match entries, shares the matcher
   detection.hpp          Detection, Proximity, DetectSink, Submode
   submode.hpp            IDetectorSubmode
   submodes/*.{hpp,cpp}   watchlist, foxhunter, flockwatch, dronewatch, blesurvey, sentinel
   scan_scheduler.*       band time-slicing over the single radio
core/ui/
   armory_screen_model.*  (totem_core) armory.* events → toggle strip + detection rows
   armory_screen_lvgl.*   (totem_ui)  luxe-tactical render
```

`ArmoryService` takes its collaborators **by reference** (the sim/caller owns them), exactly like
`MeshService` takes the stores + arbiter: `ArmoryService(IScanSource&, SignatureDb&, Watchlist&)`.

---

## 3. Observation vocabulary & signature matching

### 3.1 Observations (`observation.hpp`)
```cpp
namespace totem::armory {
using Mac = std::array<uint8_t, 6>;
enum class Band : uint8_t { Ble = 1, Wifi24 = 2 };   // also used as a bitmask

struct BleAdv {
    Mac addr{};
    int8_t rssi{0};
    std::string name;                        // may be empty
    std::vector<uint16_t> serviceUuids;      // 16-bit SIG UUIDs
    std::optional<uint16_t> companyId;       // mfr-data company id, if present
    std::vector<uint8_t> mfrData;            // raw manufacturer-specific payload (carries ODID)
};
enum class WifiType : uint8_t { Beacon, ProbeReq, ProbeResp, Data };
struct WifiFrame {
    Mac addr1{};                             // receiver / dest
    Mac addr2{};                             // transmitter / source
    int8_t rssi{0};
    uint8_t channel{0};
    WifiType type{WifiType::Beacon};
    std::vector<uint8_t> ssid;               // probe/beacon SSID bytes (may be empty = wildcard)
    std::vector<uint8_t> vendorIe;           // vendor-specific IE bytes (carries ODID on Wi-Fi)
};
struct Observation {
    Band band;
    uint64_t t_ms;
    std::variant<BleAdv, WifiFrame> data;
};
}
```

### 3.2 Signatures & matcher (`signature.hpp`, `signature_db.*`)
```cpp
enum class Category : uint8_t { Tracker, Camera, Bodycam, Drone, Glasses, Unknown };
struct Signature {
    std::string vendor;                      // "DJI", "Axon", "Flock", "Ring", ...
    Category category{Category::Unknown};
    std::vector<std::array<uint8_t,3>> ouiPrefixes;  // match first 3 MAC bytes
    std::vector<uint16_t> companyIds;
    std::vector<uint16_t> serviceUuids;
    std::vector<std::string> nameSubstrings; // case-insensitive substring
};
struct Match { std::string vendor; Category category; };
```
`SignatureDb::match(const BleAdv&) -> std::optional<Match>` and
`SignatureDb::match(const WifiFrame&) -> std::optional<Match>` apply, in order: OUI prefix (addr /
addr2), company-id, service-UUID, name substring; first hit wins. **Seed DB (compiled-in),
mirroring OUI-Spy:** Ring (Camera), Axon (Bodycam), Flock Safety (Camera), DJI/Parrot/Skydio
(Drone), Meta/Ray-Ban (Glasses). Each entry carries the match fields the research names; the
AXEOFF identifiers are encoded as the Axon signature (OUI `00:25:DF`; company-id `0x034D`;
service-UUIDs `0xFC81/0xFE6B/0xFE6C`).

### 3.3 Watchlist (`watchlist.*`)
User-owned entries with the **same** five match fields (OUI prefix / full MAC / name / service-UUID
/ company-id). `Watchlist::add(WatchEntry)` / `matches(const BleAdv&) -> std::optional<std::string>`
(returns the entry's tag). Watchlist and SignatureDb share one internal `matchFields()` helper so
the five match types behave identically in both — defined once, no divergence.

---

## 4. Submodes, the scheduler, and detection

### 4.1 The submode seam (`submode.hpp`, `detection.hpp`)
```cpp
enum class Submode : uint8_t { Watchlist, Foxhunter, FlockWatch, DroneWatch, BleSurvey, Sentinel };

struct Detection {
    Band band; Mac addr; int8_t rssi;
    std::string label;           // vendor/category, watchlist tag, or drone serial
    Submode source;
    uint64_t firstSeen, lastSeen; uint32_t hits;
};
struct Proximity { Mac addr; int8_t rssi; uint8_t closeness; };  // closeness 0..255, higher = nearer

struct DetectSink {
    virtual void onDetection(const Detection&) = 0;
    virtual void onProximity(const Proximity&) = 0;   // Foxhunter / Sentinel cadence
    virtual ~DetectSink() = default;
};

struct IDetectorSubmode {
    virtual Submode id() const = 0;
    virtual uint8_t bands() const = 0;                         // Band bitmask this submode needs
    virtual void onObservation(const Observation&, DetectSink&) = 0;
    virtual void tick(uint64_t now_ms, DetectSink&) = 0;       // proximity cadence, entry expiry
    virtual ~IDetectorSubmode() = default;
};
```

Submode behaviors:
- **Watchlist** (BLE): `BleAdv` → `SignatureDb.match` **or** `Watchlist.matches` → `Detection`
  (label = vendor/category or watchlist tag). De-dupes per `addr`, bumping `hits`/`lastSeen`.
- **BleSurvey** (BLE): like Watchlist but logs **every** adv (label = vendor if known else
  `"unknown"`); this is OUI-Spy's BLE Sniff feed minus pcap export.
- **FlockWatch** (Wi-Fi): `WifiFrame` whose addr1/addr2 OUI or probe-SSID matches the Flock
  signature → `Detection` (Camera). Models OUI-Spy's addr1/addr2 + probe-wildcard match.
- **DroneWatch** (BLE+Wi-Fi): parse Open Drone ID from `BleAdv.mfrData` / `WifiFrame.vendorIe`;
  on a valid ODID basic-ID message emit a `Detection` labeled with the drone **serial** (and, when
  a location message is present, attach lat/lon to the detection label). Malformed ODID → ignored.
- **Foxhunter** (BLE): operates on **one locked** `addr` (set via command §6). For each adv from
  that addr, map RSSI → `closeness` and emit `Proximity`; emits no generic `Detection`. Lock not
  set → does nothing.
- **Sentinel** (BLE): headless Axon detector — matches the Axon signature only; on match emits a
  `Detection` (Bodycam) **and** a `Proximity` so the service can sound the distinct "AXEOFF"
  cadence. Fully passive; no UI dependency (works with the screen off).

### 4.2 `ScanScheduler` (`scan_scheduler.*`)
The single radio can listen to **one band at a time**. Given the set of enabled submodes, the
scheduler computes the **union of needed bands**. With one band needed it pins that band; with both
it **round-robins** with a fixed dwell (`kDwellMs`, documented, e.g. 300 ms) and calls
`IScanSource::setActiveBands(mask)` at each switch. `step(now_ms)` returns the currently-active
band. This makes "all at once" honest: Wi-Fi and BLE submodes both run, but share airtime. The
`SimScanSource` only delivers observations whose band is in the active mask (modeling that the
radio physically hears only the tuned domain).

### 4.3 Hardware honesty (enforced)
- `IScanSource` exposes **`poll` + `setActiveBands`** and **no transmit**. Passivity is structural.
- Wi-Fi band is `Wifi24` only (no 5 GHz) — a single enum value; there is no 5 GHz path to misuse.
- Promiscuous cost is acknowledged: the scheduler's dwell/round-robin is the duty-cycling seam the
  power profile will drive on hardware (Sentinel mode); the sim models the time-slice, not the mA.

---

## 5. `ArmoryService` (`armory_service.*`)

`class totem::ArmoryService : public Service`, constructed
`ArmoryService(IScanSource&, SignatureDb&, Watchlist&)`; `name()` = `"armory"`. On `start(ctx)` it
stores the bus + board, builds the six submode engines, and registers the commands (§6). It owns
the `ScanScheduler` and the enabled-submode set (all disabled at start).

`tick(uint64_t now_ms)` each loop: `scheduler.step(now)` → `setActiveBands` → `scan.poll(buf)` →
route each observation to every **enabled** submode whose `bands()` includes the observation's band
→ then `submode.tick(now)` for each enabled submode. The service is the `DetectSink`:
- `onDetection` → emit `armory.detection` + a confirm haptic (throttled: one buzz per new addr,
  not per hit).
- `onProximity` → emit `armory.proximity` + a **Geiger-cadence** haptic whose interval shortens as
  `closeness` rises (Foxhunter/Sentinel); Sentinel uses a **distinct** effect id from Foxhunter.

### Event payloads (`ferrum::Value::Map`; ints are `int64`, Mac as a 6-byte byte-string)
- `armory.detection` → `{band:int, addr:Bytes[6], rssi:int, label:str, submode:int, hits:int, category:int}`
- `armory.proximity` → `{addr:Bytes[6], rssi:int, closeness:int, submode:int}`
- `armory.submode`   → `{submode:int, enabled:bool}` (emitted on every toggle)

These are the exact shapes the UI model (§7) consumes — one producer, one consumer, no divergence.

---

## 6. Commands, tiers & the security invariant

Registered on the bus by `ArmoryService::start`:

| Command | Tier | Effect |
|---|---|---|
| `armory.enable {submode:int}` | **T1** | enable one submode; emit `armory.submode` |
| `armory.disable {submode:int}` | **T1** | disable one submode |
| `armory.enable_all {}` | **T1** | enable all six (**"all at once"**) |
| `armory.disable_all {}` | **T1** | disable all |
| `armory.watchlist.add {oui?/mac?/name?/uuid?/companyId?}` | **T1** | add a user watch entry |
| `armory.foxhunter.lock {addr:Bytes[6]}` | **T1** | set Foxhunter's locked target |
| `armory.self_test {...}` | **T3** | **deferred active self-test — never auto-executes** |

**Security invariants (tested as invariants, mirroring mesh):**
1. **A received RF observation only ever produces data/events/haptics — it never dispatches a
   command.** There is no code path from `onObservation` to `Bus::dispatch`. Guard test asserts an
   inbound adv produced only detections/events and touched no privileged state.
2. **`armory.self_test` is T3** → via the hardened dispatch gate it returns `202` (challenge) and
   never executes from an external source; the active-TX capability does not exist in this slice.
   This is the seam for the arch spec's Tier-A, to be built with the SecurityService latch later.
3. Enabling/configuring submodes is **T1 (Local)** — an ordinary on-wrist user action; an
   External-source attempt at any armory command ≥ T2 is refused (`403`) by the platform gate.

---

## 7. Sim UI (`armory_screen_model.*`, `armory_screen_lvgl.*`)

`armory_screen_model.{hpp,cpp}` is **LVGL-free** (`totem_core`) and unit-tested; the LVGL render is
not unit-tested (verified by running the sim), exactly like the mesh screen.

```cpp
struct SubmodeTile { Submode id; const char* label; bool enabled; };
struct DetectRow { std::string label; Submode source; int8_t rssi; uint32_t hits; Category cat; };
class ArmoryScreenModel {
    void onEvent(const ferrum::Event&);              // armory.detection / .proximity / .submode
    const std::array<SubmodeTile,6>& tiles() const;  // the toggle strip
    const std::vector<DetectRow>& rows() const;      // the live feed (most-recent first)
};
```
`ArmoryScreenLvgl` renders with the Phase-0 `totem::ui::tokens`: an **enabled** submode tile uses
the brass accent; a detection in a surveillance category (Camera/Bodycam) gets a muted warn glyph;
RSSI renders as a small bar. `main_sim` constructs the stack, ticks it (`scheduler`/`poll` via
`ArmoryService::tick(board.clock().now_ms())`), and adds demo keys: inject a **DJI drone** adv,
inject a **Flock** Wi-Fi frame, inject an **Axon** adv, toggle a submode, enable-all, and toggle
between the watch face / mesh screen / armory screen. README keybindings updated.

---

## 8. Testing strategy

Everything host-side, TDD, no radio. Per submode: feed crafted observations, assert the detections
/proximity. Matcher: each of the five match fields hits and misses; case-insensitive name.
Scheduler: both-band enable round-robins the mask and only active-band observations arrive.
Service: enable/disable/all, event payload shapes match the UI model, haptic throttle (one buzz per
new addr), Geiger interval shortens with closeness, Sentinel effect distinct from Foxhunter.
Invariants: no observation→dispatch path; `armory.self_test` returns 202; external ≥T2 refused.
Fuzz: every-prefix decode of ODID and the Wi-Fi/vendor-IE parsers never reads out of bounds.
UI model: builds tiles + rows from the real `armory.*` payloads.

**Gate:** `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest --test-dir build
--output-on-failure` all green (Phase-0 + mesh + armory); `totem_sim` builds and runs.

---

## 9. Deferred (explicit)

| Deferred item | Why | Where it lands |
|---|---|---|
| Real BLE/Wi-Fi scan drivers + radio HAL | needs hardware | Phase 1/2 (`HwScanSource` implements `IScanSource`) |
| PCAP / radiotap / LE-LL export over USB-CDC | needs USB-CDC + storage | later spec |
| Active self-test execution + on-wrist latch | safety-critical; needs SecurityService | arch §6.1 + a self-test spec (T3 seam already here) |
| Signature-DB persistence / OTA update | needs StorageService | security-vault / companion spec |
| Sub-GHz spectrum, Wi-Fi-deauth / ultrasonic / rogue-NFC alerts, WiGLE GNSS log | extra radios/sensors | future submodes behind `IDetectorSubmode` |
| Config-lock "one-way seal" | device-security policy | security-vault spec |
| Connected-device (post-pairing) BLE sniff | TOTEM has no nRF52; advertisements only | out of scope by hardware |

---

## 10. Interfaces this spec commits to (for the plan & later specs)

- `totem::armory::IScanSource` — `poll(std::vector<Observation>&)`, `setActiveBands(uint8_t)`; **no TX**.
- `Observation` = `{Band, uint64_t t_ms, variant<BleAdv,WifiFrame>}`.
- `SignatureDb::match(BleAdv|WifiFrame) -> optional<Match>`; seed DB compiled in.
- `Watchlist` — same five match fields, shared matcher.
- `IDetectorSubmode` — `id/bands/onObservation/tick`; six implementations.
- `ScanScheduler::step(now_ms) -> Band`, drives `setActiveBands`.
- `ArmoryService(IScanSource&, SignatureDb&, Watchlist&)` — commands §6, events §5, haptics.
- `armory.*` event Map shapes §5; `armory.self_test` is the deferred **T3** active-TX seam.
