#include "core/services/wellness_service.hpp"

#include <algorithm>
#include <cmath>

namespace totem {

using wellness::IllnessState;
using wellness::SensorChannel;

namespace {

bool isVitalsChannel(SensorChannel c) {
    switch (c) {
        case SensorChannel::HeartRate:
        case SensorChannel::RrInterval:
        case SensorChannel::Spo2:
        case SensorChannel::Respiration:
        case SensorChannel::SkinTempC: return true;
        default: return false;
    }
}

ferrum::Value i64(int v) { return ferrum::Value(static_cast<int64_t>(v)); }

// Argument decode for the no-arg commands: args must be null or an empty map. Anything else
// (non-map, or unexpected keys) is rejected with kBadArgs and changes nothing.
bool argsEmpty(const ferrum::Value& args) {
    if (args.is<ferrum::Value::Null>()) return true;
    return args.is<ferrum::Value::Map>() && args.as<ferrum::Value::Map>().empty();
}

}  // namespace

WellnessService::WellnessService(wellness::ISensorSource& sensor) : sensor_(sensor) {}

void WellnessService::start(ServiceContext& ctx) {
    bus_ = &ctx.bus;
    haptics_ = &ctx.board.haptics();
    resetState_();

    // Command surface. Handlers only run when a caller dispatches; no tick/sample path ever
    // calls Bus::dispatch (wellness is sense-only). Bus::dispatch applies max(cmd.tier,
    // registered), so a caller cannot lower these.
    //
    // T1: reading the latest values is an ordinary action (allowed from External).
    bus_->registerHandler("wellness.snapshot", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        if (!argsEmpty(cmd.args)) return ferrum::CommandResult{kBadArgs, {}};
        const Snapshot s = snapshot();
        return ferrum::CommandResult{0, ferrum::Value(ferrum::Value::Map{
                                            {"hr", i64(s.hr)},
                                            {"spo2", i64(s.spo2)},
                                            {"resp", i64(s.resp)},
                                            {"rmssd", i64(s.rmssd)},
                                            {"skinTempC", i64(s.skinTempC)},
                                            {"readiness", i64(s.readiness)},
                                            {"illnessScore", i64(s.illnessScore)},
                                            {"illnessState", i64(static_cast<int>(s.illnessState))},
                                            {"coreTempC", i64(static_cast<int>(std::lround(s.coreTempC * 100.0)))},
                                            {"psi", i64(static_cast<int>(std::lround(s.psi * 10.0)))}})};
    });
    // T2: discarding the learned baseline is deliberate; Bus::dispatch refuses it from External (403).
    bus_->registerHandler("wellness.baseline.reset", ferrum::Tier::T2, [this](const ferrum::Command& cmd) {
        if (!argsEmpty(cmd.args)) return ferrum::CommandResult{kBadArgs, {}};
        resetBaseline();
        return ferrum::CommandResult{0, {}};
    });
    // T3: deferred off-device export seam. Bus::dispatch answers 202 before this body can run.
    // Inert on purpose: there is no export/transmit path, and it returns no health data, so
    // even a future confirmation path reaching it has nothing to leak.
    bus_->registerHandler("wellness.export", ferrum::Tier::T3,
                          [](const ferrum::Command&) { return ferrum::CommandResult{202, {}}; });
}

void WellnessService::resetState_() {
    baseline_ = wellness::PersonalBaseline{};
    vitals_ = wellness::VitalsWindow{};
    illness_ = wellness::IllnessRadar{};
    nights_ = wellness::NightlyAggregator{};
    trend_ = wellness::IllnessTrend{};
    thermal_ = wellness::ThermalStrain{};
    fall_ = wellness::FallGait{};
    accel_.clear();
    accelSum_ = 0;
    newestT_ = 0;
    leadRun_ = 0;
    stale_ = wellness::StaleRun{wellness::VitalsWindow::kRrSpanMs, kResyncSamples};
    skinTempC_.reset();
    skinT_ = 0;
    lastStrainMs_.reset();
    lastVitalsMs_.reset();
    lastHrMs_.reset();
    snap_ = Snapshot{};
    emittedReadiness_.reset();
    emittedIllness_.reset();
    emittedStrain_.reset();
    prevIllness_ = IllnessState::Normal;
    strainStarted_ = false;
    buf_.clear();
}

void WellnessService::resetBaseline() {
    baseline_.reset();
    nights_.reset();
    trend_.reset();
    thermal_.setBaselines(wellness::ThermalStrain::kDefaultCt0, wellness::ThermalStrain::kDefaultRestingHr);
    illness_.update(baseline_, 0, 0, 0, 0);  // unready baseline => 0 / Normal
    snap_.readiness = wellness::ReadinessScore::kWarmingUp;
    snap_.illnessScore = illness_.score();
    snap_.illnessState = illness_.state();
    prevIllness_ = IllnessState::Normal;  // re-arm the Elevated buzz
}

bool WellnessService::resting_() const {
    if (accel_.empty()) return false;
    return accelSum_ < static_cast<int64_t>(kRestingMeanMilliG) * static_cast<int64_t>(accel_.size());
}

void WellnessService::onFall_(int32_t accelMilliG) {
    publish_("wellness.fall", {{"accelMilliG", i64(accelMilliG)}});
    if (haptics_) haptics_->buzz(kHapticFall);
}

bool WellnessService::tooFarAhead_(uint64_t t_ms, uint64_t now_ms) {
    if (t_ms <= now_ms || t_ms - now_ms <= kMaxSampleLeadMs) {
        leadRun_ = 0;
        return false;
    }
    if (leadRun_ < kResyncSamples) ++leadRun_;
    return leadRun_ < kResyncSamples;  // a full run: the sensor clock really is ahead
}

void WellnessService::trackClock_(uint64_t t_ms) {
    if (!stale_.observe(t_ms, newestT_)) {
        newestT_ = std::max(newestT_, t_ms);
        return;
    }
    newestT_ = stale_.newest();
    if (skinT_ > newestT_) skinTempC_.reset();
    nights_.rewind(static_cast<uint32_t>(newestT_ / kNightMs));
}

void WellnessService::tick(uint64_t now_ms) {
    // 1. Poll and route.
    buf_.clear();
    sensor_.poll(buf_);
    bool freshVitals = false;
    bool freshHr = false;
    for (const wellness::SensorSample& s : buf_) {
        if (tooFarAhead_(s.t_ms, now_ms)) continue;
        trackClock_(s.t_ms);
        if (s.channel == SensorChannel::SkinTempC) {
            if (!skinTempC_ || s.t_ms >= skinT_) {  // a late sample never replaces a newer one
                skinTempC_ = s.value;
                skinT_ = s.t_ms;
            }
        } else if (s.channel == SensorChannel::AccelMagMilliG) {
            accel_.emplace_back(s.t_ms, s.value);
            accelSum_ += s.value;
            if (accel_.size() > kMaxAccelPoints) {
                accelSum_ -= accel_.front().second;
                accel_.pop_front();
            }
        }
        if (isVitalsChannel(s.channel)) freshVitals = true;
        if (s.channel == SensorChannel::HeartRate) freshHr = true;
        vitals_.onSample(s);
        fall_.onSample(s);
        if (fall_.fallDetected()) {  // rising edge: cleared right away
            onFall_(fall_.lastImpactMilliG());  // report the impact peak, not the confirming sample
            fall_.clearFall();
        }
    }

    // Age the accel window (relative to the newest sample time). A point later than the newest time was
    // stamped by a clock that has since been corrected (trackClock_).
    const uint64_t cutoff = newestT_ > kRestingWindowMs ? newestT_ - kRestingWindowMs : 0;
    std::erase_if(accel_, [&](const auto& p) {
        if (p.first >= cutoff && p.first <= newestT_) return false;
        accelSum_ -= p.second;
        return true;
    });

    // Current vitals.
    const std::optional<int> hr = vitals_.hr();
    const std::optional<int> spo2 = vitals_.spo2();
    const std::optional<int> resp = vitals_.respiration();
    const std::optional<int> rmssd = vitals_.rmssd();
    std::optional<int> skin;
    if (skinTempC_ && newestT_ - skinT_ <= wellness::VitalsWindow::kVitalsSpanMs) skin = skinTempC_;  // skinT_ <= newestT_

    snap_.hr = hr.value_or(0);
    snap_.spo2 = spo2.value_or(0);
    snap_.resp = resp.value_or(0);
    snap_.rmssd = rmssd.value_or(0);
    snap_.skinTempC = skin.value_or(0);

    // 3. Baseline: only on a tick with fresh vitals, and only the resting flag lets it move.
    if (freshVitals && (hr || rmssd || skin || resp)) {
        const bool rest = resting_();
        baseline_.update(rest, hr, rmssd, skin, resp);
        // Nightly trend: one summary per night (sample-clock day bucket); the trend judges it itself.
        if (const auto night = nights_.add(static_cast<uint32_t>(newestT_ / kNightMs), rest, hr, rmssd, skin, resp))
            trend_.onNight(*night);
    }

    if (freshHr) lastHrMs_ = now_ms;
    const bool hrStale = !lastHrMs_ || now_ms - *lastHrMs_ >= kHrStaleMs;
    if (!hr || hrStale) {
        // No usable heart rate. Within the stale window keep the last values (no churn); once stale,
        // decay illness/readiness and re-arm the Elevated buzz. Strain stays at its last value.
        if (hrStale) {
            illness_ = wellness::IllnessRadar{};  // 0 / Normal (NOT update(): zeros vs a ready baseline score >0)
            snap_.readiness = wellness::ReadinessScore::kWarmingUp;
            snap_.illnessScore = illness_.score();
            snap_.illnessState = illness_.state();
            prevIllness_ = IllnessState::Normal;
            emitReadinessIllness_(true);
        }
        return;
    }

    // 4. ECTemp, decimated to ~1 HR sample per minute.
    if (!lastStrainMs_ || now_ms - *lastStrainMs_ >= kStrainIntervalMs) {
        if (baseline_.ready() && baseline_.restingHr() != wellness::PersonalBaseline::kNotReady)
            thermal_.setBaselines(wellness::ThermalStrain::kDefaultCt0, baseline_.restingHr());
        thermal_.updateHr(*hr);
        lastStrainMs_ = now_ms;
        strainStarted_ = true;
    }
    snap_.coreTempC = thermal_.coreTempC();
    snap_.psi = thermal_.psi();

    // 5. Illness + readiness against the baseline.
    if (!baseline_.ready()) {
        illness_.update(baseline_, 0, 0, 0, 0);  // score 0 / Normal
        snap_.readiness = wellness::ReadinessScore::kWarmingUp;
    } else {
        if (rmssd && skin && resp) illness_.update(baseline_, *hr, *rmssd, *skin, *resp);
        if (rmssd && skin) snap_.readiness = readiness_.compute(baseline_, *hr, *rmssd, *skin);
    }
    snap_.illnessScore = illness_.score();
    snap_.illnessState = illness_.state();

    // 6. Events.
    if (freshVitals && (!lastVitalsMs_ || now_ms - *lastVitalsMs_ >= kVitalsMinIntervalMs)) {
        publish_("wellness.vitals", {{"hr", i64(snap_.hr)},
                                     {"spo2", i64(snap_.spo2)},
                                     {"resp", i64(snap_.resp)},
                                     {"rmssd", i64(snap_.rmssd)},
                                     {"skinTempC", i64(snap_.skinTempC)}});
        lastVitalsMs_ = now_ms;
    }
    emitReadinessIllness_(false);
    if (strainStarted_) {
        const std::pair<int, int> st{static_cast<int>(std::lround(snap_.coreTempC * 100.0)),
                                     static_cast<int>(std::lround(snap_.psi * 10.0))};
        if (!emittedStrain_ || *emittedStrain_ != st) {
            emittedStrain_ = st;
            publish_("wellness.strain", {{"coreTempC", i64(st.first)}, {"psi", i64(st.second)}});
        }
    }

    // 7. Illness rising into Elevated: one buzz per transition.
    if (snap_.illnessState == IllnessState::Elevated && prevIllness_ != IllnessState::Elevated && haptics_)
        haptics_->buzz(kHapticIllness);
    prevIllness_ = snap_.illnessState;
}

void WellnessService::emitReadinessIllness_(bool onlyIfPublished) {
    if (emittedReadiness_ ? *emittedReadiness_ != snap_.readiness : !onlyIfPublished) {
        emittedReadiness_ = snap_.readiness;
        publish_("wellness.readiness", {{"score", i64(snap_.readiness)}});
    }
    const std::pair<int, int> ill{snap_.illnessScore, static_cast<int>(snap_.illnessState)};
    if (emittedIllness_ ? *emittedIllness_ != ill : !onlyIfPublished) {
        emittedIllness_ = ill;
        publish_("wellness.illness", {{"score", i64(ill.first)}, {"state", i64(ill.second)}});
    }
}

void WellnessService::publish_(const char* topic, ferrum::Value::Map data) {
    if (bus_) bus_->publish(ferrum::Event{topic, ferrum::Value(std::move(data))});
}

}  // namespace totem
