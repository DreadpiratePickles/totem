# TOTEM Wellness — Sensor Fusion & Radars Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to
> implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the simulator slice of TOTEM's Wellness layer — sensor fusion into daily radars
(readiness, illness early-warning, thermal strain, fall/gait) against a personal baseline, all
TDD'd on the desktop behind a fake sensor source.

**Architecture:** One `ISensorSource` HAL seam emits `SensorSample`s; pure deterministic analyzers
(`VitalsWindow`, `PersonalBaseline`, `IllnessRadar`, `ThermalStrain`, `ReadinessScore`, `FallGait`)
consume them; `WellnessService` routes samples, owns the baseline, emits `wellness.*` events, drives
haptics, and exposes a privacy-aware command surface (export is a deferred T3 off-device seam).

**Tech Stack:** C++20, host build (no ESP-IDF), standard library only for `totem_core`; LVGL/SDL2
only in `totem_ui`/`main_sim`. GoogleTest. Builds on Phase 0 (`ferrum::Bus`, `Service`, `hal::IBoard`/
`IHaptics`, `tokens.hpp`) and reuses the mesh/armory service precedents.

**Spec:** `docs/firmware-wellness-spec.md`

## Global Constraints

- C++20, host build, no ESP-IDF headers. Namespaces: `totem::wellness` (core), `totem` (service),
  `totem::ui` (screen). Reuse `ferrum::*` and Phase-0 `totem::hal::*`.
- `totem_core` stays LVGL-free: wellness core + `wellness_service.*` + `wellness_screen_model.*` must
  not include any LVGL header. LVGL only in `wellness_screen_lvgl.*` and `main_sim.cpp`.
- Services never call each other directly — only via `ferrum::Bus`.
- **Non-medical framing:** no diagnostic/BP claims anywhere in code comments or labels; core temp is
  an "estimate"; readings are personal trends. **Read-only sensing:** `ISensorSource` has `poll` only.
- Temps are centi-°C (`int`), accel is milli-g magnitude (`int`); event ints are int64.
- Time is injected (`now_ms` / sample `t_ms`); never sleep or read a wall clock in logic under test.
- Full gate: `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest --test-dir build
  --output-on-failure` (Phase-0 + mesh + armory + wellness all green); `totem_sim` builds and runs.
  Build dir is `firmware/build` (run cmake from `firmware/`); `git add` new files before commit.

## Review Focus

- **HRV / statistics on small or empty windows** → RMSSD/SDNN must not divide by zero or read an
  empty buffer; a min-sample gate returns a defined "not enough data" value. *(Task 2.)*
- **ECTemp Kalman numerical behavior** → deterministic for fixed input (golden value), stays in a
  plausible °C band, never NaN/Inf; PSI clamps to [0,10]. *(Task 5.)*
- **Baseline warm-up** → before `baseline.ready()`, IllnessRadar and Readiness return defined safe
  values (Normal/0, warming-up sentinel), never garbage from an empty baseline. *(Tasks 3/4/6.)*
- **Fall false positives** → a free-fall dip alone, or an impact alone, is NOT a fall; only
  dip-then-impact within the window latches; `clearFall()` resets. *(Task 7.)*
- **Privacy / export** → `wellness.export` (T3) returns 202 and never emits health data; any wellness
  command ≥T2 from `Source::External` is refused (403); no sample→`Bus::dispatch` path. *(Task 9.)*

---

### Task 1: Sensor seam + sample vocabulary + SimSensorSource

**Files:** Create `firmware/core/wellness/sample.hpp`, `sensor_source.hpp`, `sim_sensor_source.{hpp,cpp}`;
modify `firmware/CMakeLists.txt` (+`sim_sensor_source.cpp` to `totem_core`), `firmware/tests/CMakeLists.txt`
(+`wellness/test_sim_sensor_source.cpp`); Test `firmware/tests/wellness/test_sim_sensor_source.cpp`.

**Produce (exact):** `SensorChannel` enum {HeartRate,RrInterval,Spo2,Respiration,SkinTempC,AmbientTempC,
AccelMagMilliG}; `struct SensorSample{SensorChannel channel; int32_t value; uint64_t t_ms;};`
`struct ISensorSource{ virtual void poll(std::vector<SensorSample>&)=0; virtual ~ISensorSource()=default; };`
`class SimSensorSource : public ISensorSource { void inject(SensorChannel,int32_t,uint64_t); void poll(...) override; };`
(FIFO queue; `poll` drains all queued samples in order; no actuation method.)

- [ ] **Step 1: Failing test** — `TEST(SimSensorSource, InjectsAndDrainsFifo)`: inject HR, SkinTempC,
  AccelMagMilliG at t=1,2,3; `poll` returns all three in order; a second `poll` is empty.
- [ ] **Step 2: Run; verify fail** (from firmware/): `cmake -B build -DTOTEM_TESTS=ON && cmake --build
  build` then `ctest --test-dir build -R SimSensorSource`.
- [ ] **Step 3: Implement** headers + source; CMake wiring.
- [ ] **Step 4: Run; verify pass**, then full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): sensor sample vocabulary + ISensorSource + SimSensorSource"`

---

### Task 2: VitalsWindow + HRV (RMSSD/SDNN)

**Files:** Create `firmware/core/wellness/vitals_window.{hpp,cpp}`; modify both CMake lists; Test
`firmware/tests/wellness/test_vitals_window.cpp`. **Consume:** Task 1 (`SensorSample`, `SensorChannel`).

**Produce:** `class VitalsWindow { void onSample(const SensorSample&); std::optional<int> hr() const;
std::optional<int> spo2() const; std::optional<int> respiration() const; std::optional<int> rmssd()
const; std::optional<int> sdnn() const; };` Rolling windows (document spans; HR/SpO2/resp mean over
last ~60 s; HRV over last ~5 min of RR). `rmssd()`=round(sqrt(mean((RR[i]−RR[i−1])²))); `sdnn()`=round(
population stddev of RR); both `nullopt` until ≥ kMinRr (document, e.g. 5) RR samples. Mean helpers
return nullopt on empty window.

- [ ] **Step 1: Failing tests** — `TEST(VitalsWindow, RmssdSdnnMatchHandComputed)`: feed a known RR
  series (e.g. {800,810,790,805,815} ms) and assert rmssd()/sdnn() equal the hand-computed rounded
  values; `TEST(VitalsWindow, EmptyAndBelowMinAreNullopt)`: no samples → all nullopt; 2 RR (< kMinRr)
  → rmssd nullopt (no div-by-zero); `TEST(VitalsWindow, HrMeanOverWindow)`: feed HR samples → hr()
  is their mean.
- [ ] **Step 2–4:** fail → implement (guard empty/one-element windows) → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): VitalsWindow + HRV (RMSSD/SDNN)"`

---

### Task 3: PersonalBaseline (EWMA + warm-up + resting gate)

**Files:** Create `firmware/core/wellness/baseline.{hpp,cpp}`; CMake; Test
`firmware/tests/wellness/test_baseline.cpp`. **Consume:** Task 1.

**Produce:** `class PersonalBaseline { void update(bool resting, std::optional<int> hr,
std::optional<int> rmssd, std::optional<int> skinTempC, std::optional<int> respiration); bool ready()
const; int restingHr() const; int hrv() const; int skinTempC() const; int respiration() const; void
reset(); };` EWMA per channel (document α, e.g. α=0.05 in fixed-point or double); **updates only when
`resting==true`** and the channel value is present; `ready()` true after ≥ kWarmup (document, e.g. 20)
resting updates. Before ready, the getters return a defined sentinel (document) — callers gate on
`ready()`. `reset()` clears counts + values.

- [ ] **Step 1: Failing tests** — `TEST(Baseline, WarmupGate)`: < kWarmup resting updates → !ready;
  ≥ kWarmup → ready; `TEST(Baseline, EwmaConverges)`: feed a constant resting HR → restingHr()
  converges to it; `TEST(Baseline, NonRestingIgnored)`: updates with resting=false don't move the
  baseline or the ready count; `TEST(Baseline, Reset)`: reset → !ready again.
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): PersonalBaseline (EWMA + warm-up + resting gate)"`

---

### Task 4: IllnessRadar (multi-signal deviation)

**Files:** Create `firmware/core/wellness/illness_radar.{hpp,cpp}`; CMake; Test
`firmware/tests/wellness/test_illness_radar.cpp`. **Consume:** Task 3 (`PersonalBaseline`).

**Produce:** `enum class IllnessState{Normal,Watch,Elevated};` `class IllnessRadar { void update(const
PersonalBaseline&, int hr, int rmssd, int skinTempC, int respiration); int score() const; IllnessState
state() const; };` Per the spec §3.3 soft thresholds (resting HR up, HRV down, skin temp up, resp up →
0..1 each), `score()`=round(100·weighted mean) (document weights), `state()` Normal<25 / Watch 25–59 /
Elevated≥60. If `!baseline.ready()` → score 0, Normal.

- [ ] **Step 1: Failing tests** — `TEST(IllnessRadar, EachSignalRaisesScore)`: a ready baseline; raise
  HR well above baseline (others nominal) → score rises and state ≥ Watch; repeat for temp-up,
  HRV-down, resp-up; `TEST(IllnessRadar, BaselineNotReadyIsNormal)`: unready baseline → score 0,
  Normal; `TEST(IllnessRadar, AllSignalsAdverseElevated)`: all four adverse → state Elevated (≥60).
- [ ] **Step 2–4:** fail → implement (pin the thresholds/weights from the spec) → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): IllnessRadar multi-signal early-warning"`

---

### Task 5: ThermalStrain (ECTemp Kalman + Moran PSI)

**Files:** Create `firmware/core/wellness/thermal_strain.{hpp,cpp}`; CMake; Test
`firmware/tests/wellness/test_thermal_strain.cpp`. **Consume:** Task 1 (HR values; driven by the service).

**Produce:** `class ThermalStrain { void updateHr(int hr_bpm); double coreTempC() const; void
setBaselines(double ct0, int restingHr); double psi() const; };` Implement the **ECTemp EKF** with the
EXACT Buller constants from spec §3.4 (`a=-4.5714,b=384.4286,c=-7887.1`, `γ=0.000484`, `σ²=18.88²` (corrected 2026-11-24),
`CT₀=37.1`, `v₀=0`; `H=2a·CT⁻+b`; `K=v⁻H/(H²v⁻+σ²)`; `CT=CT⁻+K(HR−(aCT⁻²+bCT⁻+c))`; `v=(1−KH)v⁻`).
**Moran PSI** = clamp(`5(CT−CT0)/(39.5−CT0)+5(HR−HR0)/(180−HR0)`, 0, 10); CT0=37.1 or set baseline,
HR0=resting baseline or 60 fallback (document; `updateHr` stores the latest HR for PSI).

- [ ] **Step 1: Failing tests** — `TEST(ThermalStrain, EkfDeterministicGolden)`: feed a fixed HR ramp
  (e.g. 60,80,100,120,140,160 at 1/min) and assert `coreTempC()` after the series equals a GOLDEN
  value you compute once by hand/calc (to ~0.01 °C) and that it stays within [36.5, 40.0]; never NaN.
  `TEST(ThermalStrain, PsiClamps)`: extreme HR/CT → psi() within [0,10]; resting HR, resting CT →
  psi ≈ 0. `TEST(ThermalStrain, ConvergesTowardNominal)`: a steady 60 bpm keeps CT near 37.x.
- [ ] **Step 2–4:** fail → implement (double math; guard the denominators 39.5−CT0 and 180−HR0) →
  pass + full suite. Compute and record the golden CT value in the test + report.
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): ThermalStrain ECTemp Kalman + Moran PSI"`

---

### Task 6: ReadinessScore

**Files:** Create `firmware/core/wellness/readiness.{hpp,cpp}`; CMake; Test
`firmware/tests/wellness/test_readiness.cpp`. **Consume:** Task 3 (`PersonalBaseline`).

**Produce:** `class ReadinessScore { int compute(const PersonalBaseline&, int restingHr, int rmssd,
int skinTempC) const; };` Returns −1 if `!baseline.ready()`; else fuse three normalized deviations
(resting HR lower=better, HRV higher=better, skin-temp deviation smaller=better) each mapped to 0..100
via a documented linear band, weighted mean (document weights, e.g. HRV 0.5 / restHR 0.3 / temp 0.2),
clamped 0..100.

- [ ] **Step 1: Failing tests** — `TEST(Readiness, WarmupSentinel)`: unready → −1; `TEST(Readiness,
  AtBaselineIsHigh)`: values equal to baseline → a high score (document the "neutral" score, e.g.
  ~70+); `TEST(Readiness, AdverseDeviationLowersScore)`: much higher resting HR + lower HRV → a
  strictly lower score than at-baseline; clamped within 0..100.
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): ReadinessScore from baseline deviations"`

---

### Task 7: FallGait (fall detection + cadence)

**Files:** Create `firmware/core/wellness/fall_gait.{hpp,cpp}`; CMake; Test
`firmware/tests/wellness/test_fall_gait.cpp`. **Consume:** Task 1 (`SensorSample` AccelMagMilliG).

**Produce:** `class FallGait { void onSample(const SensorSample&); bool fallDetected() const; void
clearFall(); int cadence() const; uint32_t steps() const; };` Document constants: `kFreeFallMilliG`
(e.g. 400), `kImpactMilliG` (e.g. 2500), `kImpactWindowMs` (e.g. 2000), step-peak threshold. **Fall:**
a sample `< kFreeFallMilliG` arms a timer; an impact `> kImpactMilliG` within `kImpactWindowMs`
latches `fallDetected()`; `clearFall()` resets the latch. **Gait:** count magnitude peaks above the
step threshold → `steps()`; `cadence()` = steps/min over a recent window. Ignores non-accel samples.

- [ ] **Step 1: Failing tests** — `TEST(FallGait, DipThenImpactIsFall)`: feed 300 (free-fall) then
  3000 (impact) within the window → fallDetected(); clearFall() → false. `TEST(FallGait,
  DipOrImpactAloneIsNotFall)`: a lone dip, and a lone impact, each → NOT a fall. `TEST(FallGait,
  ImpactAfterWindowIsNotFall)`: dip then impact AFTER kImpactWindowMs → not a fall. `TEST(FallGait,
  CadenceFromPeaks)`: a periodic accel series → nonzero steps()/cadence().
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): FallGait fall detection + step cadence"`

---

### Task 8: WellnessService — routing, baseline, events, haptics

**Files:** Create `firmware/core/services/wellness_service.{hpp,cpp}`; CMake (+core, +test); Test
`firmware/tests/services/test_wellness_service.cpp`. **Consume:** Phase-0 `Service`/`ServiceContext`/
`IHaptics`, `boards/sim/sim_board.*` (`lastHapticEffect()`), Tasks 1–7. Read `core/services/
armory_service.cpp` for the Service pattern (store bus+board on start, emit `Value::Map` events, read
`ctx.board.haptics()`; SimBoard records `lastHapticEffect()`).

**Produce:** `class totem::WellnessService : public Service`, constructed `WellnessService(wellness::
ISensorSource&)`; `name()=="wellness"`. `start(ctx)`: store bus+board; own `PersonalBaseline` + the
six analyzers. `tick(uint64_t now_ms)`: `sensor_.poll(buf)`; feed each sample to VitalsWindow + FallGait
(+ others as relevant); derive a **resting flag** from recent AccelMagMilliG mean < a documented
threshold; `baseline.update(resting, vitals...)`; decimate HR to ~1/min into ThermalStrain; update
IllnessRadar + ReadinessScore from VitalsWindow + baseline; emit a periodic `wellness.vitals` and, on
change, `wellness.readiness` / `wellness.illness` / `wellness.strain`; on a FallGait edge emit
`wellness.fall` + a **distinct** fall haptic; on illness state rising to **Elevated**, buzz **once per
transition**. Event Map shapes EXACTLY per spec §4.

- [ ] **Step 1: Failing tests** (recording bus subscriber + `SimBoard::lastHapticEffect()` / a counting
  haptics board like the armory test) — `TEST(WellnessService, EmitsVitalsFromSamples)`: inject HR/SpO2/
  RR samples, tick → a `wellness.vitals` event with the spec Map shape. `TEST(WellnessService,
  FallBuzzesDistinct)`: inject a free-fall then impact, tick → a `wellness.fall` event + a haptic whose
  effect id differs from the illness buzz. `TEST(WellnessService, IllnessElevatedBuzzesOncePerTransition)`:
  warm the baseline, then inject an adverse burst that drives Elevated across several ticks → exactly
  one illness buzz. `TEST(WellnessService, RestingFlagGatesBaseline)`: samples with high accel
  (non-resting) don't advance the baseline toward ready.
- [ ] **Step 2–4:** fail → implement the tick pipeline + decimation + resting gate + haptics → pass +
  full suite. Document the vitals-emit cadence, HR decimation, resting threshold, and the two haptic ids.
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): WellnessService routing + baseline + events + haptics"`

---

### Task 9: WellnessService — commands, tiers & privacy invariants

**Files:** Modify `firmware/core/services/wellness_service.{hpp,cpp}`; Test
`firmware/tests/services/test_wellness_service_privacy.cpp`. **Consume:** Task 8, `ferrum::Bus`/
`Command`/`Tier`/`Source` (read `core/bus/command.hpp`,`bus.hpp`); match `armory_service.cpp` /
`mesh_service.cpp` tier-registration + arg-decode style.

**Produce:** register handlers in `start`: `wellness.snapshot` (**T1** → result Map of latest vitals/
readiness/illness/strain), `wellness.baseline.reset` (**T2** → `baseline.reset()`), `wellness.export`
(**T3** → inert, never executes; the gate returns 202 — the deferred off-device export seam). Decode
args defensively (garbage → a defined non-OK code, document; never crash).

- [ ] **Step 1: Failing tests** — `TEST(WellnessPriv, SnapshotReturnsData)`: dispatch `wellness.snapshot`
  (T1, Local) → code 0 and a Map with the vitals keys. `TEST(WellnessPriv, BaselineResetIsT2)`:
  `wellness.baseline.reset` (T2, Local) → code 0, baseline no longer ready; same command from
  `Source::External` → 403. `TEST(WellnessPriv, ExportIsTier3)`: `wellness.export` (T3, External) →
  202, NOT executed, no health data in the result. `TEST(WellnessPriv, SampleNeverDispatches)`: a bus
  spy failing on any dispatch; feed samples + tick → only `wellness.*` events, no command dispatch.
- [ ] **Step 2–4:** fail → implement handlers + inert export → pass + full suite. Confirm no
  sample→`dispatch` path.
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): command surface + tiers + privacy invariants"`

---

### Task 10: Sim UI — Wellness screen (readiness ring + tiles) + wiring

**Files:** Create `firmware/core/ui/wellness_screen_model.{hpp,cpp}` (LVGL-free, totem_core),
`wellness_screen_lvgl.{hpp,cpp}` (totem_ui); modify `app/main_sim.cpp`, `firmware/CMakeLists.txt`,
`firmware/tests/CMakeLists.txt`, `firmware/README.md`; Test `firmware/tests/ui/test_wellness_screen_model.cpp`.
**Consume:** `wellness.*` events (Task 8 — read `wellness_service.cpp` for exact shapes), `WellnessService`.
Follow `core/ui/armory_screen_model.*` / `mesh_screen_model.*` precedent + `tokens.hpp`.

**Produce:** `struct WellnessView{int readiness; int hr,spo2,resp,rmssd,skinTempC; int illnessScore,
illnessState; int coreTempC,psi; bool fallActive;};` `class WellnessScreenModel{ void onEvent(const
ferrum::Event&); const WellnessView& view() const; };` updating from the five `wellness.*` topics.
`WellnessScreenLvgl` renders with tokens (brass readiness ring hero; vitals tiles; illness chip muted
until Watch/Elevated, warn when Elevated; strain readout; fall banner). Model + test are LVGL-free.
`main_sim`: construct `SimSensorSource` + `WellnessService`, register + tick each loop; demo keys feed
a healthy burst, an illness burst, a heat burst, and trigger a fall; extend the `t` screen-cycle to
include wellness (face/mesh/armory/wellness). README updated.

- [ ] **Step 1: Failing test** (model only, NO LVGL) — `TEST(WellnessScreenModel,
  BuildsViewFromBusEvents)`: publish `wellness.vitals` + `wellness.readiness` + `wellness.illness`
  using the SAME Map shapes WellnessService emits (read them from wellness_service.cpp); assert
  `view().hr`, `view().readiness`, `view().illnessState` reflect them.
- [ ] **Step 2: Run; verify fail** — `ctest --test-dir build -R WellnessScreenModel`.
- [ ] **Step 3: Implement** the model (match the exact Map keys), `WellnessScreenLvgl`, and the
  main_sim wiring; keep model + test LVGL-free (model→totem_core, lvgl→totem_ui).
- [ ] **Step 4:** tests pass, full suite, then build `totem_sim` and run headless under
  `SDL_VIDEODRIVER=dummy` (clean start/exit; note visual not eyeballed).
- [ ] **Step 5: Commit** — `git commit -m "feat(wellness): sim Wellness screen + demo keys + wiring"`

---

## Interface summary (consistency check)

- `SensorSample={SensorChannel,int32_t value,uint64_t t_ms}` (temps centi-°C, accel milli-g) — Task 1.
- `VitalsWindow` (optional hr/spo2/resp/rmssd/sdnn) — Task 2, consumed by Tasks 4/6/8.
- `PersonalBaseline` (ready/resting-gated EWMA/reset) — Task 3, consumed by Tasks 4/6/8.
- `IllnessRadar` (score/state), `ThermalStrain` (coreTempC/psi, ECTemp+PSI §3.4), `ReadinessScore`
  (0..100/−1), `FallGait` (fallDetected/clearFall/cadence/steps) — Tasks 4–7, driven by Task 8.
- `wellness.vitals/.readiness/.illness/.strain/.fall` Map shapes — emitted Task 8, consumed Task 10.
- `wellness.export` = deferred **T3** off-device seam — Task 9.
