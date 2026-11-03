#include "core/services/capture_service.hpp"

#include <utility>

#include "core/capture/ble_ll_phdr.hpp"
#include "core/capture/pcap_writer.hpp"
#include "core/capture/radiotap.hpp"

namespace totem {

namespace {

// Defensive arg decoders: false on a missing key, wrong type or out-of-range value.
bool decodeBand(const ferrum::Value& args, armory::Band& out) {
    const ferrum::Value* v = args.get("band");
    if (!v || !v->is<int64_t>()) return false;
    const int64_t n = v->as<int64_t>();
    if (n != static_cast<int64_t>(armory::Band::Ble) && n != static_cast<int64_t>(armory::Band::Wifi24))
        return false;
    out = static_cast<armory::Band>(n);
    return true;
}

bool decodeChannel(const ferrum::Value& args, uint8_t& out) {
    const ferrum::Value* v = args.get("channel");
    if (!v || !v->is<int64_t>()) return false;
    const int64_t n = v->as<int64_t>();
    if (n < 0 || n > 0xFF) return false;
    out = static_cast<uint8_t>(n);
    return true;
}

}  // namespace

CaptureService::CaptureService(capture::ICaptureSource& source)
    : source_(source), wifi_(capture::kLinktypeRadiotap), ble_(capture::kLinktypeBleLlPhdr) {}

void CaptureService::start(ServiceContext& ctx) {
    bus_ = &ctx.bus;
    wifi_.clear();
    ble_.clear();
    capturing_ = false;
    hop_ = false;
    band_ = armory::Band::Wifi24;
    channel_ = 0;
    havePublished_ = false;

    // Capture control is an ordinary user action on a passive receiver: T1. Dispatch's effective
    // tier is max(cmd.tier, registered), so a caller cannot lower these. A bad arg returns
    // {kBadArgs, null} and changes nothing.
    bus_->registerHandler("capture.start", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        armory::Band band{};
        uint8_t channel = 0;
        if (!decodeBand(cmd.args, band) || !decodeChannel(cmd.args, channel))
            return ferrum::CommandResult{kBadArgs, {}};
        capturing_ = true;
        band_ = band;
        channel_ = channel;
        publishState_(true);
        return ferrum::CommandResult{0, {}};
    });
    bus_->registerHandler("capture.stop", ferrum::Tier::T1, [this](const ferrum::Command&) {
        capturing_ = false;  // buffers are kept
        publishState_(true);
        return ferrum::CommandResult{0, {}};
    });
    bus_->registerHandler("capture.hop", ferrum::Tier::T1, [this](const ferrum::Command& cmd) {
        const ferrum::Value* v = cmd.args.get("on");
        if (!v || !v->is<bool>()) return ferrum::CommandResult{kBadArgs, {}};
        hop_ = v->as<bool>();
        publishState_(true);
        return ferrum::CommandResult{0, {}};
    });
    bus_->registerHandler("capture.clear", ferrum::Tier::T1, [this](const ferrum::Command&) {
        wifi_.clear();
        ble_.clear();
        publishState_(true);
        return ferrum::CommandResult{0, {}};
    });

    // KEYSTONE: exporting captured traffic off-device is sensitive, so it is Tier-3. A direct
    // dispatch is answered 202 by the bus and never reaches this lambda; it runs only when the
    // Security-Vault re-dispatches it as Source::Confirmed after a Local crown-hold security.confirm.
    // The sole side effect is the capture.exported event (the active band's libpcap blob).
    bus_->registerHandler("armory.pcap.export", ferrum::Tier::T3, [this](const ferrum::Command&) {
        const uint32_t linktype =
            band_ == armory::Band::Ble ? capture::kLinktypeBleLlPhdr : capture::kLinktypeRadiotap;
        std::vector<uint8_t> blob = activeBuffer().exportPcap();
        const int64_t size = static_cast<int64_t>(blob.size());
        bus_->publish(ferrum::Event{
            "capture.exported",
            ferrum::Value(ferrum::Value::Map{{"linktype", ferrum::Value(static_cast<int64_t>(linktype))},
                                             {"bytes", ferrum::Value(size)},
                                             {"pcap", ferrum::Value(std::move(blob))}})});
        return ferrum::CommandResult{0, {}};
    });
}

void CaptureService::tick(uint64_t /*now_ms*/) {
    buf_.clear();
    source_.poll(buf_);
    if (capturing_) {
        for (const capture::CapturedFrame& f : buf_) {
            if (f.band != band_) continue;
            if (f.band == armory::Band::Wifi24)
                wifi_.append(f.t_us, capture::wrapRadiotap(f));
            else
                ble_.append(f.t_us, capture::wrapBleLlPhdr(f));
        }
    }
    publishState_(false);
}

void CaptureService::publishState_(bool force) {
    if (!bus_) return;
    const capture::CaptureBuffer& b = activeBuffer();
    const size_t frames = b.frameCount();
    const size_t bytes = b.byteCount();
    if (!force && havePublished_ && pubCapturing_ == capturing_ && pubBand_ == band_ &&
        pubChannel_ == channel_ && pubFrames_ == frames && pubBytes_ == bytes)
        return;
    havePublished_ = true;
    pubCapturing_ = capturing_;
    pubBand_ = band_;
    pubChannel_ = channel_;
    pubFrames_ = frames;
    pubBytes_ = bytes;
    bus_->publish(ferrum::Event{
        "capture.state",
        ferrum::Value(ferrum::Value::Map{{"capturing", ferrum::Value(capturing_)},
                                         {"band", ferrum::Value(static_cast<int64_t>(band_))},
                                         {"channel", ferrum::Value(static_cast<int64_t>(channel_))},
                                         {"frames", ferrum::Value(static_cast<int64_t>(frames))},
                                         {"bytes", ferrum::Value(static_cast<int64_t>(bytes))}})});
}

}  // namespace totem
