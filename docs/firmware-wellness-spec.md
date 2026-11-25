# TOTEM Wellness — Sensor Fusion & Daily Radars (Feature Spec)

**Status:** approved · **Layer:** feature spec, builds on `docs/firmware-os-architecture-spec.md` §5
**Precedents:** mesh (`firmware-mesh-comms-spec.md`) and Armory (`firmware-armory-spec.md`) — same
simulator-first, service-on-the-bus, HAL-seam shape.

Wellness is TOTEM's **body-telemetry** layer: it fuses on-wrist vitals into a small set of daily
"radars" — readiness, an illness early-warning, thermal strain, and fall/gait safety — against a
personal baseline. Everything is TDD'd on the desktop behind a fake sensor source; **no sensor
hardware**.

> **Non-medical, personal-prototype framing (binding).** TOTEM is not a medical device and makes
> **no diagnostic or mmHg claims**. Cuffless blood pressure is **out** (clinically rejected in the
> research). Core temperature is an **estimate** from heart rate, labeled as such. Every reading is
> a personal-trend signal, not a diagnosis; the UI and docs say so. (Arch spec §5.)

---

## 0. Scope (first wellness slice)

The arch spec lists a large wellness corpus. This spec delivers a **coherent daily core** and defers
the rest to a follow-up spec. Each analyzer is a pure, deterministic unit driven by injected samples
and an injected clock.

**In scope:**
1. Sensor seam `ISensorSource` + `SimSensorSource` (inject/replay synthetic streams).
2. The sample vocabulary (`SensorSample`: HR, RR-interval, SpO2, respiration, skin temp, accel, ambient).
3. `VitalsWindow` — rolling HR/SpO2/respiration + HRV (RMSSD/SDNN) from RR intervals.
4. `PersonalBaseline` — rolling resting baselines (HR, HRV, skin temp, respiration) with a warm-up gate.
5. `IllnessRadar` — multi-signal baseline-deviation early-warning (score + state).
6. `ThermalStrain` — ECTemp-style HR→core-temp Kalman estimate + Moran PSI.
7. `ReadinessScore` — fuse resting-HR / HRV / temp deviations into a 0–100 daily readiness.
8. `FallGait` — IMU fall detection (free-fall → impact) + step cadence.
9. `WellnessService` — route samples to analyzers, own the baseline, emit `wellness.*` events, buzz
   on a fall and on illness-elevated; a small command surface with privacy-aware tiers.
10. Sim UI — a readiness ring + vitals/strain/illness tiles, wired into `main_sim`.

**Out of scope — deferred to a later wellness spec / hardware:**
- Apnea screener, full sleep staging, EDA stress, cycle tracking (each needs richer sensor modeling).
- Real sensor drivers + the BHI260AP 24/7 motion/wrist-gating HAL (hardware phase; `HwSensorSource`).
- The **seal-only life-log** persistence of wellness data (security-vault spec owns at-rest crypto).
- `[EMG-later]` continuous neuromotor auth; its **gait** half here is a non-biometric trend only.

---

## 1. Architecture & placement

Three-layer split as always. New code: `firmware/core/wellness/` (LVGL-free, `totem_core`),
`firmware/core/services/wellness_service.*`, `firmware/core/ui/wellness_screen_*` (model in core,
LVGL in `totem_ui`).

```
app/main_sim.cpp ── constructs SimSensorSource + WellnessService, registers + ticks it, demo keys
        │ (bus only)                                     feed synthetic vitals / trigger a fall
core/services/wellness_service.*  ── Service; owns baseline + the analyzers; routes samples;
        │                             emits wellness.* ; buzzes on fall / illness-elevated
core/wellness/
   sample.hpp           SensorChannel, SensorSample
   sensor_source.hpp    ISensorSource (poll)              [HAL seam, read-only]
   sim_sensor_source.*  inject + replay a synthetic stream
   vitals_window.*      rolling HR/SpO2/resp + HRV (RMSSD/SDNN)
   baseline.*           PersonalBaseline (rolling resting baselines + warm-up gate)
   illness_radar.*      multi-signal deviation score + state
   thermal_strain.*     ECTemp Kalman (HR->core temp) + Moran PSI
   readiness.*          0..100 readiness from baseline deviations
   fall_gait.*          IMU fall detection + step cadence
core/ui/
   wellness_screen_model.*  (core) wellness.* events -> ring + tiles
   wellness_screen_lvgl.*   (totem_ui) luxe-tactical render
```

`WellnessService` takes its collaborators **by reference** (sim/caller owns them), like Mesh/Armory:
`WellnessService(wellness::ISensorSource&)` — it constructs and owns the baseline + analyzers.

---

## 2. Sample vocabulary & sensor seam

```cpp
namespace totem::wellness {
enum class SensorChannel : uint8_t {
    HeartRate,      // bpm
    RrInterval,     // ms between beats (for HRV)
    Spo2,           // percent
    Respiration,    // breaths/min
    SkinTempC,      // °C * 100 (centi-degrees), integer
    AmbientTempC,   // °C * 100
    AccelMagMilliG, // |accel| in milli-g (1000 = 1 g) — a scalar magnitude is enough for fall/cadence
};
struct SensorSample { SensorChannel channel; int32_t value; uint64_t t_ms; };

struct ISensorSource {                                  // read-only: no actuation
    virtual void poll(std::vector<SensorSample>& out) = 0;   // append samples since last poll; non-blocking
    virtual ~ISensorSource() = default;
};
class SimSensorSource : public ISensorSource {          // test/sim adapter
public:
    void inject(SensorChannel, int32_t value, uint64_t t_ms);
    void poll(std::vector<SensorSample>& out) override;      // drains the queue (FIFO)
};
}
```
Using a scalar `int32_t value` per channel (temps in centi-°C, accel as a milli-g magnitude) keeps
the vocabulary tiny and integer-only — no floats on the wire, no vector math seam needed for this
slice. Analyzers convert to the units they reason in.

---

## 3. Analyzers (pure, deterministic, injected-clock)

Each analyzer consumes `SensorSample`s (`onSample`) and exposes a typed current reading; `WellnessService`
feeds them and reads them on `tick`. The math below is **pinned** so implementers transcribe, not invent.

### 3.1 `VitalsWindow` (`vitals_window.*`)
Rolling windows (documented spans, e.g. last 60 s for HR/SpO2/resp, last 5 min of RR for HRV):
- `hr()`, `spo2()`, `respiration()` — latest smoothed value (mean over the window).
- **HRV from RR intervals:** `rmssd()` = sqrt(mean((RR[i]-RR[i-1])²)) over the RR window;
  `sdnn()` = population stddev of RR. Returns 0 (or `std::optional`) until ≥ a min count (document, e.g. 5 RR).
All integer/`double` math on host; document the window spans and min-sample gates.

### 3.2 `PersonalBaseline` (`baseline.*`)
Rolling resting baselines for HR, HRV(RMSSD), SkinTempC, Respiration — an exponentially-weighted
mean (EWMA, documented α, e.g. α=0.05) updated only from **resting** samples (the service passes
"resting" when AccelMagMilliG recent mean < a documented threshold). A **warm-up gate**: baselines
are `not ready` until ≥ N updates (document, e.g. 20); analyzers that need a baseline no-op until ready.
`reset()` clears them. Exposes `ready()`, `restingHr()`, `hrv()`, `skinTempC()`, `respiration()`.

### 3.3 `IllnessRadar` (`illness_radar.*`)
Early-warning from multi-signal deviation vs baseline (needs `baseline.ready()`):
- Per signal, a deviation in "adverse" direction: resting HR **up**, HRV **down**, skin temp **up**,
  respiration **up**. Convert each to a 0..1 contribution via a documented soft threshold (e.g. HR:
  +5 bpm over baseline → 0.5, +10 → 1.0; temp: +0.3 °C → 0.5, +0.6 → 1.0; HRV: −20% → 0.5, −40% → 1.0;
  resp: +3 brpm → 0.5, +6 → 1.0). `score()` = round(100 * weighted mean of contributions) (document
  weights). `state()` = Normal (<25) / Watch (25–59) / Elevated (≥60). Before baseline ready → Normal, score 0.

### 3.4 `ThermalStrain` (`thermal_strain.*`)
**ECTemp (Buller et al., USARIEM) Kalman estimate of core temp from sequential HR** — pin these:
- Observation model (HR as a function of core temp CT): `HR = a·CT² + b·CT + c`,
  `a=-4.5714, b=384.4286, c=-7887.1`.
- Extended Kalman per HR update (1/min cadence; the service decimates HR to ~1/min):
  - Predict: `CT⁻=CT_prev`, `v⁻=v_prev+γ`, process variance `γ=0.000484`.
  - Linearize: `H = 2a·CT⁻ + b`. Observation noise `σ=18.88` bpm, so `σ²=356.4544` (corrected 2026-11-24: 18.88 was used as the variance).
  - Gain `K = v⁻·H / (H²·v⁻ + σ²)`; Update `CT = CT⁻ + K·(HR_obs − (a·CT⁻²+b·CT⁻+c))`; `v=(1−K·H)·v⁻`.
  - Init `CT₀=37.1`, `v₀=0`.
- `coreTempC()` returns the current CT estimate (°C, double).
- **Moran PSI** (Physiological Strain Index): `PSI = 5·(CT−CT0)/(39.5−CT0) + 5·(HR−HR0)/(180−HR0)`,
  clamped `[0,10]`, where CT0=baseline/initial core (37.1 if no baseline), HR0=resting HR baseline
  (fallback 60). `psi()` returns the clamped value. Document the fallbacks.

### 3.5 `ReadinessScore` (`readiness.*`)
0..100 daily readiness (needs baseline ready, else returns a documented "warming up" sentinel, e.g. −1):
fuse three normalized deviations — resting HR (lower=better), HRV RMSSD (higher=better), skin-temp
deviation (closer to baseline=better) — each mapped to 0..100 via a documented linear band, then a
weighted mean (document weights, e.g. HRV 0.5, restHR 0.3, temp 0.2). Clamp 0..100.

### 3.6 `FallGait` (`fall_gait.*`)
From `AccelMagMilliG` samples:
- **Fall:** a free-fall dip (`mag < kFreeFallMilliG`, e.g. 400) followed within a window
  (`kImpactWindowMs`, e.g. 2000) by an impact spike (`mag > kImpactMilliG`, e.g. 2500) → one
  `fallDetected()` edge (latched until `clearFall()`). Document constants.
- **Gait:** step cadence (steps/min) from counting accel-magnitude peaks above a documented
  threshold within a window; `cadence()` and cumulative `steps()`. Gait is a **non-biometric trend**
  (the `[EMG-later]` note): no identity claim.

---

## 4. `WellnessService` (`wellness_service.*`)

`class totem::WellnessService : public Service`, constructed `WellnessService(wellness::ISensorSource&)`;
`name()=="wellness"`. On `start(ctx)`: store bus+board; own the baseline + the six analyzers.
`tick(uint64_t now_ms)`: `sensor_.poll(buf)`; route each sample to every analyzer's `onSample`; feed
the baseline (passing a resting flag derived from recent AccelMagMilliG); decimate HR to ~1/min into
ThermalStrain; then emit a periodic `wellness.vitals` snapshot and, on change, `wellness.readiness`,
`wellness.illness`, `wellness.strain`; on a fall edge emit `wellness.fall` + a distinct haptic; when
illness `state` rises to Elevated, emit the state change + a gentle haptic (once per transition, not
per tick).

### Event payloads (`ferrum::Value::Map`; ints int64; non-medical trend values)
- `wellness.vitals`    → `{hr:int, spo2:int, resp:int, rmssd:int, skinTempC:int}`
- `wellness.readiness` → `{score:int}` (−1 = warming up)
- `wellness.illness`   → `{score:int, state:int}` (0 Normal / 1 Watch / 2 Elevated)
- `wellness.strain`    → `{coreTempC:int, psi:int}` (coreTempC in centi-°C; psi ×10, i.e. 0..100)
- `wellness.fall`      → `{accelMilliG:int}`
These are the exact shapes the UI model (§6) consumes — one producer, one consumer, no divergence.

---

## 5. Commands, tiers & privacy

Registered by `WellnessService::start`:

| Command | Tier | Effect |
|---|---|---|
| `wellness.snapshot` `{}` | **T1** | return the latest vitals/readiness/illness/strain as a result Map |
| `wellness.baseline.reset` `{}` | **T2** | reset `PersonalBaseline` (a deliberate personal action) |
| `wellness.export` `{}` | **T3** | **deferred** — exporting the health log leaves the device; never auto-executes (202), hook for the security-vault/companion export |

**Privacy posture (documented, tested where it bites):** wellness readings stay **on-device** — the
service only publishes bus events and returns command results; it never transmits. A received bus/RF
message can never make the service emit or export health data beyond these handlers. `wellness.export`
is **T3** so bulk health data can never leave the device without the (future) on-wrist latch, mirroring
the Armory `self_test` seam. Baseline reset is **T2** (not casually external).

---

## 6. Sim UI (`wellness_screen_model.*`, `wellness_screen_lvgl.*`)

`wellness_screen_model.*` is **LVGL-free** (`totem_core`) and unit-tested; the LVGL render is verified
by running the sim (not unit-tested), exactly like mesh/armory screens.
```cpp
struct WellnessView {
    int readiness;        // −1 = warming up
    int hr, spo2, resp, rmssd, skinTempC;
    int illnessScore; int illnessState;       // 0/1/2
    int coreTempC; int psi;                   // psi ×10
    bool fallActive;
};
class WellnessScreenModel {
    void onEvent(const ferrum::Event&);       // wellness.vitals/.readiness/.illness/.strain/.fall
    const WellnessView& view() const;
};
```
`WellnessScreenLvgl` renders with `totem::ui::tokens`: a **readiness ring** (brass arc) as the hero,
vitals tiles below, an illness chip (muted until Watch/Elevated, warn accent when Elevated), a strain
readout, and a fall banner when `fallActive`. `main_sim` constructs `SimSensorSource` + `WellnessService`,
registers + ticks it, and adds demo keys: feed a healthy vitals burst, feed an "illness" burst (raised
HR/temp, lowered HRV), feed a heat burst (rising HR → strain), trigger a fall (free-fall then impact),
and cycle the visible screen (watch-face / mesh / armory / wellness). README keybindings updated.

---

## 7. Testing strategy

Host-side, TDD, no sensors. Per analyzer: feed crafted sample series, assert the reading.
- VitalsWindow: RMSSD/SDNN against hand-computed values; window roll-off; min-sample gate.
- Baseline: EWMA convergence; warm-up gate; resting-only updates; reset.
- IllnessRadar: each signal drives score/state; below-baseline-ready → Normal; thresholds at boundaries.
- ThermalStrain: a known HR series converges CT into a documented band; PSI clamps [0,10]; EKF is
  deterministic (fixed output for fixed input). **Pin a golden value** for a fixed HR ramp.
- Readiness: endpoints (perfect baseline → high; large adverse deviation → low); warm-up sentinel.
- FallGait: free-fall→impact within window = fall; impact alone or dip alone = no fall; cadence from
  a periodic accel series; latch + clear.
- Service: event Map shapes; fall → distinct haptic; illness-Elevated transition buzzes once; HR
  decimation into ThermalStrain; resting flag gates baseline.
- Commands/privacy: snapshot T1 returns data; baseline.reset T2; `wellness.export` T3 → 202 (never
  exports); external ≥T2 refused (403); no sample→dispatch path.
- UI model: builds the view from the real `wellness.*` payloads.

**Gate:** `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest` all green (Phase-0 + mesh
+ armory + wellness); `totem_sim` builds and runs.

---

## 8. Deferred (explicit)

| Deferred | Why | Where |
|---|---|---|
| Apnea screener, sleep staging, EDA stress, cycle tracking | each a substantial analyzer | a follow-up wellness spec |
| Real sensor drivers + BHI260AP 24/7 gating HAL | needs hardware | Phase 1/2 (`HwSensorSource`) |
| Seal-only life-log (at-rest health-data crypto) | device-security policy | security-vault spec |
| Health-data export off device | leaves device; needs on-wrist latch | companion/security spec (T3 seam here) |
| `[EMG-later]` neuromotor auth | needs the EMG system | EMG phase (gait trend only here) |
| Cuffless blood pressure | clinically rejected; no mmHg claims | **not planned** |

---

## 9. Interfaces this spec commits to

- `wellness::ISensorSource` — `poll(std::vector<SensorSample>&)`; read-only (no actuation).
- `SensorSample = {SensorChannel, int32_t value, uint64_t t_ms}` (temps centi-°C, accel milli-g).
- `VitalsWindow` (rmssd/sdnn/hr/spo2/respiration), `PersonalBaseline` (ready/resting baselines/reset),
  `IllnessRadar` (score/state), `ThermalStrain` (coreTempC/psi, ECTemp+PSI constants §3.4),
  `ReadinessScore` (0..100/−1), `FallGait` (fallDetected/clearFall/cadence/steps).
- `WellnessService(ISensorSource&)` — commands §5, events §4, haptics.
- `wellness.*` event Map shapes §4; `wellness.export` = deferred **T3** off-device seam.
