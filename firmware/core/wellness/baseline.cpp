#include "core/wellness/baseline.hpp"

#include <algorithm>
#include <cmath>

namespace totem::wellness {

void PersonalBaseline::Channel::feed(std::optional<int> v) {
    if (!v) return;
    if (!seeded) {
        value = static_cast<double>(*v);
        variance = 0.0;
        seeded = true;
    } else {
        // West's incremental EWMA: the mean update below is algebraically identical to the old
        // value = kAlpha*x + (1-kAlpha)*value, so mean behaviour is unchanged. The variance is the
        // matching exponentially-weighted estimate (diff*incr = kAlpha*diff^2 >= 0, so it stays >= 0).
        const double x = static_cast<double>(*v);
        const double diff = x - value;
        const double incr = kAlpha * diff;
        value += incr;
        variance = (1.0 - kAlpha) * (variance + diff * incr);
    }
}

void PersonalBaseline::update(bool resting, std::optional<int> hr, std::optional<int> rmssd,
                              std::optional<int> skinTempC, std::optional<int> respiration) {
    if (!resting) return;
    hr_.feed(hr);
    hrv_.feed(rmssd);
    temp_.feed(skinTempC);
    resp_.feed(respiration);
    if (restingUpdates_ < kWarmup) ++restingUpdates_;
}

bool PersonalBaseline::ready() const { return restingUpdates_ >= kWarmup; }

int PersonalBaseline::get(const Channel& c) const {
    if (!ready() || !c.seeded) return kNotReady;
    return static_cast<int>(std::lround(c.value));
}

int PersonalBaseline::restingHr() const { return get(hr_); }
int PersonalBaseline::hrv() const { return get(hrv_); }
int PersonalBaseline::skinTempC() const { return get(temp_); }
int PersonalBaseline::respiration() const { return get(resp_); }

double PersonalBaseline::sdGet(const Channel& c) const {
    if (!ready() || !c.seeded) return kNotReadySd;
    return std::sqrt(c.variance);
}

double PersonalBaseline::restingHrSd() const { return sdGet(hr_); }
double PersonalBaseline::hrvSd() const { return sdGet(hrv_); }
double PersonalBaseline::skinTempSd() const { return sdGet(temp_); }
double PersonalBaseline::respirationSd() const { return sdGet(resp_); }

void PersonalBaseline::reset() {
    restingUpdates_ = 0;
    hr_ = {};
    hrv_ = {};
    temp_ = {};
    resp_ = {};
}

// ---- Nightly baseline (W-4) ----

int NightlyAggregator::Acc::mean() const {
    return n > 0 ? static_cast<int>(std::lround(sum / static_cast<double>(n))) : PersonalBaseline::kNotReady;
}

std::optional<NightSummary> NightlyAggregator::close() {
    std::optional<NightSummary> out;
    if (open_ && samples_ >= kMinNightSamples) {
        NightSummary s;
        s.nightId = id_;
        s.samples = samples_;
        s.hr = hr_.mean();
        s.hrv = hrv_.mean();
        s.skinTempC = temp_.mean();
        s.respiration = resp_.mean();
        out = s;
    }
    samples_ = 0;
    hr_ = hrv_ = temp_ = resp_ = Acc{};
    return out;
}

std::optional<NightSummary> NightlyAggregator::add(uint32_t nightId, bool resting, std::optional<int> hr,
                                                   std::optional<int> hrv, std::optional<int> skinTempC,
                                                   std::optional<int> respiration) {
    std::optional<NightSummary> done;
    if (!open_) {
        open_ = true;
        id_ = nightId;
    } else if (nightId < id_) {
        return std::nullopt;  // out-of-order night id: ignored
    } else if (nightId > id_) {
        done = close();
        id_ = nightId;
    }
    if (resting) {
        hr_.add(hr);
        hrv_.add(hrv);
        temp_.add(skinTempC);
        resp_.add(respiration);
        ++samples_;
    }
    return done;
}

void NightlyAggregator::reset() {
    open_ = false;
    id_ = 0;
    samples_ = 0;
    hr_ = hrv_ = temp_ = resp_ = Acc{};
}

void NightlyAggregator::rewind(uint32_t nightId) {
    if (open_ && id_ > nightId) reset();
}

void NightlyBaseline::Ch::feed(int v) {
    const double x = static_cast<double>(v);
    if (nights == 0) {
        value = x;
        variance = 0.0;
    } else {
        const double diff = x - value;
        const double incr = kNightAlpha * diff;
        value += incr;
        variance = (1.0 - kNightAlpha) * (variance + diff * incr);
    }
    ++nights;
}

bool NightlyBaseline::ready() const {
    return std::any_of(ch_.begin(), ch_.end(), [](const Ch& c) { return c.nights >= kMinNights; });
}

double NightlyBaseline::floorOf(NightChannel c) {
    switch (c) {
        case NightChannel::Hr: return kFloorHr;
        case NightChannel::Hrv: return kFloorHrv;
        case NightChannel::SkinTemp: return kFloorTemp;
        case NightChannel::Resp: return kFloorResp;
    }
    return 1.0;
}

double NightlyBaseline::mean(NightChannel c) const {
    const Ch& ch = ch_[static_cast<std::size_t>(c)];
    return ch.nights > 0 ? ch.value : -1.0;
}

double NightlyBaseline::sd(NightChannel c) const {
    const Ch& ch = ch_[static_cast<std::size_t>(c)];
    return std::max(std::sqrt(ch.variance), floorOf(c));
}

std::array<double, kNightChannels> NightlyBaseline::adverseZ(const NightSummary& n) const {
    std::array<double, kNightChannels> z{};
    const int vals[kNightChannels] = {n.hr, n.hrv, n.skinTempC, n.respiration};
    for (std::size_t i = 0; i < kNightChannels; ++i) {
        const Ch& ch = ch_[i];
        const NightChannel c = static_cast<NightChannel>(i);
        if (vals[i] < 0 || !ready(c)) continue;  // absent or unready channel contributes nothing
        const double dev = (c == NightChannel::Hrv) ? ch.value - vals[i] : vals[i] - ch.value;
        z[i] = dev / sd(c);
    }
    return z;
}

void NightlyBaseline::update(const NightSummary& n) {
    const int vals[kNightChannels] = {n.hr, n.hrv, n.skinTempC, n.respiration};
    bool any = false;
    for (std::size_t i = 0; i < kNightChannels; ++i) {
        if (vals[i] < 0) continue;
        ch_[i].feed(vals[i]);
        any = true;
    }
    if (any) ++nights_;
}

void NightlyBaseline::reset() {
    ch_ = {};
    nights_ = 0;
}

}  // namespace totem::wellness
