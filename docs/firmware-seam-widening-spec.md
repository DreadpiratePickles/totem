# TOTEM R2 — Data-Path Seam Widening (spec)

**Cycle:** R2 of the remediation roadmap (`docs/sota-audit-2026-11-04.md`).
**Goal:** widen the sensor and RF observation seams so the SOTA algorithm cycles (R4 wellness, R5
Armory) have the inputs they need, and introduce an event-driven motion-hub seam so gait/step/fall can
move off the MCU. **Additive only** — every change is a new field, channel, or type; the current 380
tests stay green and no detection/wellness behavior changes in this cycle.

**Non-goals (deferred):** the connectivity HAL seams (`IRadio`/`IGnss`/`INfc`/`IPower`) belong to R6
(Meshtastic); the algorithms that *consume* these new fields are R4/R5; PHY/channel *control* on the
scan seam is R5. This cycle only makes the data expressible and emits it from the sim.

**Spec this implements against:** `docs/sota-audit-2026-11-04.md` §1–§3 and §5.

## Global constraints
- C++17, LVGL-free `totem_core`; no new third-party deps.
- Pure value types only in the vocab headers — no behavior, no transmit-capable members (the passive-
  only invariant is load-bearing: neither seam gains a send/actuate method).
- Back-compatible defaults: every new field has a default that reproduces today's behavior, so existing
  sim scripts, services, and tests compile and pass unchanged.
- Follow existing style: `enum class … : uint8_t`, brace-init defaults, doc comment per type.

## Review focus (edge cases to pin with tests)
- A `SensorSample` built the old 3-field way still works and reads `quality == Unknown`.
- A `BleAdv`/`WifiFrame` built the old way has empty `serviceData`/`ies` and the neutral defaults.
- `MotionEvent` ordering from `IMotionHub::poll` is FIFO and drains (same contract as `poll` elsewhere).
- Widening `WifiFrame` to an IE *list* must not break the existing single-`vendorIe` consumers until
  R5 migrates them — keep `vendorIe` as a derived convenience or migrate consumers in the same cycle.

---

## 1. Wellness sensor vocabulary (`core/wellness/sample.hpp`)

### 1a. New channels (append to `SensorChannel`, preserving existing values/order)
Current: `HeartRate, RrInterval, Spo2, Respiration, SkinTempC, AmbientTempC, AccelMagMilliG`.
Append (new values, so existing serialized order is untouched):
- `AccelX, AccelY, AccelZ` — per-axis accel, milli-g (enables orientation + ML fall input).
- `GyroX, GyroY, GyroZ` — angular rate, milli-deg/s.
- `HeatFluxWm2` — skin heat flux, mW/m² (gSKIN XM via ADS1220).
- `Eda` — electrodermal activity, micro-siemens ×1000.
- `PpgPerfusionIndex` — perfusion index ×100 (PPG signal strength / wear proxy).
- `BaroPa` — barometric pressure, Pa (vertical-velocity for fall confirmation).

### 1b. Per-sample quality (new field on `SensorSample`)
```cpp
enum class SampleQuality : uint8_t { Unknown = 0, Good, Fair, Poor };
struct SensorSample {
    SensorChannel channel;
    int32_t value;
    uint64_t t_ms;
    SampleQuality quality = SampleQuality::Unknown;  // new; default preserves old call sites
};
```
`Unknown` is the default so the 4th argument is optional and every existing `SensorSample{c,v,t}` still
compiles. R4 will have `VitalsWindow` reject `Poor` RR/HR and report valid-sample %.

**Consumers to leave behavior-identical this cycle:** `VitalsWindow`, `baseline`, `illness_radar`,
`readiness`, `thermal_strain`, `fall_gait`, `wellness_service`, `SimSensorSource` — they ignore the new
fields/channels for now (switch defaults already drop unknown channels).

---

## 2. Motion-hub seam (`core/hal/motion_hub.hpp`, new)

An **event/FIFO** seam modelling a smart sensor hub (BHI260AP/BHI360) that classifies motion on-chip so
the MCU sleeps. Defined here; the fall/gait *rewrite* to consume it is R4.

```cpp
namespace totem::hal {
enum class MotionKind : uint8_t {
    Step,          // one or more steps; count in `count`
    ActivityStill, ActivityWalk, ActivityRun, ActivityVehicle,  // activity classification change
    WristRaise,    // wake gesture
    FallCandidate, // impact that passed the hub's pre-trigger; needs host confirmation (R4)
};
struct MotionEvent {
    MotionKind kind;
    uint64_t t_ms;
    uint32_t count = 0;   // steps for Step; 0 otherwise
    int16_t magMilliG = 0; // peak |a| for FallCandidate; 0 otherwise
};
struct IMotionHub {
    // Append hub events since the last poll; FIFO; non-blocking. No actuation method.
    virtual void poll(std::vector<MotionEvent>& out) = 0;
    virtual ~IMotionHub() = default;
};
}  // namespace totem::hal
```
Sim: `boards/sim` gains a `SimMotionHub` that replays a scripted `std::vector<MotionEvent>` (same shape
as `SimSensorSource`/`SimScanSource`). Not yet wired into `IBoard` — a standalone seam this cycle; R4
wires the fall/gait consumer and (if needed) exposes it on the board.

---

## 3. Armory observation vocabulary (`core/armory/observation.hpp`)

### 3a. `BleAdv` additions (new fields, defaulted)
```cpp
enum class BleAddrType : uint8_t { Public = 0, RandomStatic, RandomResolvable, RandomNonResolvable };
enum class BlePhy : uint8_t { Le1M = 0, Le2M, LeCoded };
struct ServiceData { uint16_t uuid; std::vector<uint8_t> bytes; };

struct BleAdv {
    Mac addr{};
    int8_t rssi{0};
    std::string name;
    std::vector<uint16_t> serviceUuids;
    std::optional<uint16_t> companyId;
    std::vector<uint8_t> mfrData;
    // --- R2 additions ---
    BleAddrType addrType{BleAddrType::Public};   // gate OUI matching on this (R5)
    std::vector<ServiceData> serviceData;        // AD type 0x16 — ODID 0xFFFA, trackers 0xFCB2/0xFEAA (R5)
    BlePhy phy{BlePhy::Le1M};
    std::optional<int8_t> txPower;               // AD 0x0A, if present
};
```
This is what unblocks the **R1-carried ODID correctness fix** (ODID is a Service-Data AD, not
manufacturer-data), tracker detection, and public-vs-random OUI gating.

### 3b. `WifiFrame` additions
```cpp
struct InfoElement { uint8_t tagId; std::vector<uint8_t> bytes; };  // ordered as received
enum class WifiType : uint8_t { Beacon, ProbeReq, ProbeResp, Data, Action };  // + Action (NAN/ODID)

struct WifiFrame {
    Mac addr1{};
    Mac addr2{};
    int8_t rssi{0};
    uint8_t channel{0};
    WifiType type{WifiType::Beacon};
    std::vector<uint8_t> ssid;
    std::vector<uint8_t> vendorIe;        // kept for back-compat; first vendor IE
    // --- R2 additions ---
    Mac addr3{};                          // BSSID
    std::vector<InfoElement> ies;         // ordered IE list (probe-request fingerprinting, R5)
    uint16_t seq{0};                      // sequence number
};
```
`vendorIe` stays so current FlockWatch/DroneWatch compile; R5 migrates them to `ies` and populates the
new fields in the sim.

### 3c. Scan config (minimal)
No `IScanSource` method change this cycle. (PHY/channel control is R5.) `SimScanSource` is extended to
let a scripted observation carry the new fields.

---

## 4. Sim + test deliverables
- `SimSensorSource` / `SimScanSource`: accept and replay the new fields (defaults when unspecified).
- `SimMotionHub`: new, replays `MotionEvent`s.
- Tests: construct-old-way-defaults-hold (quality `Unknown`, empty `serviceData`/`ies`); sim emits new
  fields verbatim; `IMotionHub` FIFO drain; and a compile/behavior check that every existing wellness
  and armory test still passes unchanged (the suite is the regression gate).

## 5. Done = 
Suite green at **≥380** (all prior tests unchanged + new vocab/sim/hub tests), no behavior change to
detection or wellness, and R4/R5 can now read quality, per-axis motion, hub events, BLE service-data +
address-type, and the Wi-Fi IE list.
