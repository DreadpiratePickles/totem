#pragma once

// WellnessService: assembles the wellness analyzers into one running service.
//
// Owns PersonalBaseline, VitalsWindow, IllnessRadar, ThermalStrain, ReadinessScore, FallGait,
// the rolling accel window (resting detection), the latest-skin-temp tracker, the ECTemp
// decimation timer and the illness-state-transition memory. Holds a reference to the sensor
// source (must outlive the service). Task 9 adds the bus COMMAND surface: it calls
// resetBaseline() and reads baseline()/snapshot(), which are therefore public.
//
// Invariant: a polled sample produces ONLY bus events + haptics, never a bus dispatch (the
// wellness layer is sense-only). Time is injected via tick(now_ms); no wall clock is read.
//
// Timebase: sample t_ms and tick()'s now_ms are assumed to share one clock. Windows that
// age data out (vitals, accel, skin temp) are keyed by the NEWEST sample t_ms seen on any
// channel; now_ms is used for the ECTemp decimation, the vitals-event throttle, HR staleness and
// the lead gate.
//   Lead gate: a sample stamped more than kMaxSampleLeadMs ahead of now_ms is dropped whole (no
//   analyzer sees it), so one bad future timestamp changes nothing. If kResyncSamples such samples
//   arrive in a row the sensor clock really runs ahead of now_ms and they are believed.
//   Resync: believed samples that were wrong after all cannot stick either. The newest-sample clock
//   follows VitalsWindow's rule (kResyncSamples samples in a row, each more than kRrSpanMs behind);
//   then everything stamped later than the corrected clock is dropped (accel window, skin temp, open
//   night). FallGait has its own, stricter rule (see fall_gait.hpp).
//
// tick(now_ms) pipeline:
//   1. sensor.poll(buf). Every sample goes to VitalsWindow and FallGait; the latest SkinTempC
//      (VitalsWindow has no skin-temp accessor) and a rolling AccelMagMilliG window are tracked
//      here. A fall latched by a sample is handled immediately (event + buzz + clearFall), so a
//      fall is a rising edge by construction and two falls in one poll give two events.
//   2. resting = the accel window is non-empty AND its mean < kRestingMeanMilliG (1200 milli-g,
//      ~1 g still). The window is the last kRestingWindowMs (10 s) of accel sample time, at most
//      kMaxAccelPoints samples (a frozen clock would otherwise grow it without bound). No accel
//      data in the window => NOT resting (unknown is treated conservatively, so it never trains
//      the baseline).
//   3. baseline.update(resting, hr, rmssd, skinTempC, resp) once per tick that received at least
//      one fresh vitals-channel sample (HR/RR/SpO2/Resp/SkinTemp) and has any channel value.
//      So the baseline step is the tick cadence: tick at ~1 Hz. Idle ticks never advance warm-up.
//      skinTempC is the latest SkinTempC sample if within kVitalsSpanMs (60 s) of the newest
//      sample time, else absent.
//      Staleness: no usable HR (hr() absent, or no HeartRate sample for kHrStaleMs = 120 s of now_ms)
//      => return before steps 4-7 (strain frozen, no vitals event). Once stale, illness decays to
//      0/Normal, readiness to -1, the Elevated buzz is re-armed, and those two changes are published
//      on change (no buzz). Within the stale window the last values are kept.
//   3b. nightly trend (W-4): the same resting step also feeds NightlyAggregator, keyed by a night id =
//      newest sample t_ms / kNightMs (a day bucket of the injected sample clock; there is no wall clock
//      or sleep detector yet, so this is a stand-in for "one night"). When the night id moves on, the
//      closed night's summary goes to IllnessTrend::onNight(night): nightly z-scores vs the personal
//      nightly baseline, a one-sided CuSum across nights, and a bounded freeze that keeps ill nights out
//      of the baseline. The trend judges the night from its own data. The live illness state (5) is NOT
//      used: its baseline follows the last minute of resting ticks, so it is Normal again long before an
//      ill night closes. Read-only via nightlyTrend(); no bus event or command exposes it yet.
//      resetBaseline() clears it as well.
//   4. ECTemp: when hr() is available and (never updated || now_ms - lastUpdate >= kStrainIntervalMs
//      (60000 ms)), thermal.setBaselines(kDefaultCt0, baseline resting HR if ready) then
//      thermal.updateHr(hr). Decimates HR to ~1/min as ThermalStrain requires.
//   5. illness: baseline not ready => update with zeros => score 0 / Normal (IllnessRadar's own
//      unready guard) and readiness -1. Ready and hr+rmssd+skin+resp all present => illness
//      update. Ready and hr+rmssd+skin present => readiness.compute. Missing vitals keep the
//      last value.
//   6. events (all gated on hr() being available):
//        wellness.vitals     on a tick with a fresh vitals sample, throttled to one per
//                            kVitalsMinIntervalMs (1000 ms) of now_ms (first always emits)
//        wellness.readiness  when the score changes (first evaluation included: -1 = warming up)
//        wellness.illness    when (score, state) changes
//        wellness.strain     when (coreTempC centi, psi*10) changes; only after the first ECTemp update
//   7. illness state rising into Elevated (previous != Elevated) => ONE buzz kHapticIllness per
//      transition, never per tick. A baseline reset returns the state to Normal, re-arming it.
//
// Bus events (ferrum::Value::Map; ALL ints are int64):
//   wellness.vitals    {hr:int, spo2:int, resp:int, rmssd:int, skinTempC:int}
//                      hr bpm, spo2 %, resp breaths/min, rmssd ms, skinTempC centi-degC (3650=36.50 C);
//                      a channel with no current value is 0 (rmssd is 0 until 5 RR intervals)
//   wellness.readiness {score:int}                  0..100, -1 = warming up
//   wellness.illness   {score:int, state:int}       score 0..100; state 0=Normal 1=Watch 2=Elevated
//   wellness.strain    {coreTempC:int, psi:int}     coreTempC = round(ct*100) centi-degC; psi = round(psi*10) (0..100)
//   wellness.fall      {accelMilliG:int}            the impact sample's |accel| in milli-g
//
// Bus commands (registered in start(); args must be null or an empty map, else {kBadArgs 400, null}):
//   wellness.snapshot        T1  -> {0, Map{hr,spo2,resp,rmssd,skinTempC,readiness,illnessScore,illnessState,
//                                          coreTempC (centi-degC), psi (x10)}}  all int64, same units as events
//   wellness.baseline.reset  T2  -> 0 (External is refused 403 by Bus::dispatch)
//   wellness.export          T3  -> inert stub; Bus::dispatch answers 202 and never runs it. No export path,
//                                   no health data is ever returned or sent.
//
// Haptics (IHaptics::buzz(uint8_t effect)). Ids are disjoint from MeshService (1, 2) and
// ArmoryService (0x10, 0x40..0x5F, 0x80..0x9F):
//   kHapticFall    = 0x20  fall detected
//   kHapticIllness = 0x21  illness radar rose to Elevated

#include <cstdint>
#include <deque>
#include <optional>
#include <utility>
#include <vector>

#include "core/services/service.hpp"
#include "core/wellness/baseline.hpp"
#include "core/wellness/fall_gait.hpp"
#include "core/wellness/illness_radar.hpp"
#include "core/wellness/readiness.hpp"
#include "core/wellness/sample.hpp"
#include "core/wellness/sensor_source.hpp"
#include "core/wellness/stale_run.hpp"
#include "core/wellness/thermal_strain.hpp"
#include "core/wellness/vitals_window.hpp"

namespace totem {

class WellnessService final : public Service {
public:
    static constexpr int kBadArgs = 400;  // command result: malformed args (same code as ArmoryService)
    static constexpr uint8_t kHapticFall = 0x20;
    static constexpr uint8_t kHapticIllness = 0x21;
    static constexpr uint64_t kNightMs = 24ull * 60ull * 60ull * 1000ull;  // night-id bucket (see 3b)
    static constexpr int32_t kRestingMeanMilliG = 1200;
    static constexpr uint64_t kRestingWindowMs = 10000;
    static constexpr uint64_t kStrainIntervalMs = 60000;
    static constexpr uint64_t kVitalsMinIntervalMs = 1000;
    // HR is "stale" once no HeartRate sample has arrived for this long (now_ms based, so it also
    // works when the whole sensor stream stops and the sample-time windows never age out). On
    // staleness illness decays to 0/Normal, readiness to -1, and the Elevated buzz is re-armed;
    // the changes are published (on change) with no buzz. Strain is left at its last value.
    static constexpr uint64_t kHrStaleMs = 120000;

    // Timestamp handling (see Timebase). Engineering choices, not from a published study.
    static constexpr uint64_t kMaxSampleLeadMs = 60000;  // sample further ahead of now_ms: not believed
    static constexpr std::size_t kResyncSamples = wellness::VitalsWindow::kResyncSamples;
    static constexpr std::size_t kMaxAccelPoints = 2000;  // resting window count cap (10 s at 200 Hz)

    // Latest values the service holds (0 for a channel with no current value). For Task 9's snapshot.
    struct Snapshot {
        int hr = 0, spo2 = 0, resp = 0, rmssd = 0, skinTempC = 0;
        int readiness = -1;
        int illnessScore = 0;
        wellness::IllnessState illnessState = wellness::IllnessState::Normal;
        double coreTempC = wellness::ThermalStrain::kDefaultCt0;
        double psi = 0.0;
    };

    explicit WellnessService(wellness::ISensorSource& sensor);

    const char* name() override { return "wellness"; }
    // Stores bus + board and resets every analyzer to its initial state.
    void start(ServiceContext& ctx) override;

    // Drive polling, analysis, events and haptics from the injected clock.
    void tick(uint64_t now_ms);

    // Clears the personal baseline (back to warming-up) and the values derived from it.
    // The next tick re-evaluates and emits any change.
    void resetBaseline();

    const wellness::PersonalBaseline& baseline() const { return baseline_; }
    const wellness::IllnessTrend& nightlyTrend() const { return trend_; }
    Snapshot snapshot() const { return snap_; }
    int readiness() const { return snap_.readiness; }
    int illnessScore() const { return snap_.illnessScore; }
    wellness::IllnessState illnessState() const { return snap_.illnessState; }
    double coreTempC() const { return snap_.coreTempC; }
    double psi() const { return snap_.psi; }

private:
    void resetState_();
    void publish_(const char* topic, ferrum::Value::Map data);
    void onFall_(int32_t accelMilliG);
    // Publishes wellness.readiness / wellness.illness when changed. With onlyIfPublished, a topic that
    // has never been published stays silent (decay with nothing ever reported emits nothing).
    void emitReadinessIllness_(bool onlyIfPublished);
    bool resting_() const;
    bool tooFarAhead_(uint64_t t_ms, uint64_t now_ms);  // the lead gate
    void trackClock_(uint64_t t_ms);                    // newestT_ and its resync
    void eraseAccel_(uint64_t from, uint64_t to);       // keeps accel samples with from <= t <= to

    wellness::ISensorSource& sensor_;
    ferrum::Bus* bus_ = nullptr;
    hal::IHaptics* haptics_ = nullptr;

    wellness::PersonalBaseline baseline_;
    wellness::VitalsWindow vitals_;
    wellness::IllnessRadar illness_;
    wellness::NightlyAggregator nights_;
    wellness::IllnessTrend trend_;
    wellness::ThermalStrain thermal_;
    wellness::ReadinessScore readiness_;
    wellness::FallGait fall_;

    // Rolling accel window for the resting flag: (t_ms, milli-g), oldest first.
    std::deque<std::pair<uint64_t, int32_t>> accel_;
    int64_t accelSum_ = 0;
    uint64_t newestT_ = 0;                // newest sample t_ms on any channel
    std::size_t leadRun_ = 0;             // consecutive samples beyond the lead gate
    wellness::StaleRun stale_{wellness::VitalsWindow::kRrSpanMs, kResyncSamples};
    std::optional<int> skinTempC_;        // latest SkinTempC sample (centi-degC)
    uint64_t skinT_ = 0;                  // its t_ms
    std::optional<uint64_t> lastStrainMs_;  // now_ms of the last ECTemp update
    std::optional<uint64_t> lastVitalsMs_;  // now_ms of the last wellness.vitals event
    std::optional<uint64_t> lastHrMs_;      // now_ms of the last tick that polled a HeartRate sample

    Snapshot snap_;
    // Last-emitted values for change detection.
    std::optional<int> emittedReadiness_;
    std::optional<std::pair<int, int>> emittedIllness_;
    std::optional<std::pair<int, int>> emittedStrain_;
    wellness::IllnessState prevIllness_ = wellness::IllnessState::Normal;
    bool strainStarted_ = false;

    std::vector<wellness::SensorSample> buf_;
};

}  // namespace totem
