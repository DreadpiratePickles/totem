#pragma once

// CaptureService: passive raw-frame capture control + routing (Armory II / PCAP).
//
// Owns two rolling CaptureBuffers: Wi-Fi (radiotap, linktype 127) and BLE (LL PHDR, linktype 256).
// Holds a reference to the ICaptureSource (must outlive the service). Capture is OFF until
// capture.start. Task 6 adds the T3 armory.pcap.export handler on top: it uses the "active band"
// buffer via activeBuffer() and the bus via bus().
//
// "Active band" = the band of the LAST capture.start (default Wifi24 before any start). It is the
// only band whose frames are buffered, the band whose buffer feeds capture.state frames/bytes, and
// the band whose buffer Task 6 exports. It persists across capture.stop (buffers are kept).
//
// tick(now_ms) pipeline:
//   1. source.poll(buf)  (always drained, even while stopped, so the source never backs up)
//   2. if capturing, each frame whose band == activeBand is framed (Wi-Fi -> wrapRadiotap,
//      BLE -> wrapBleLlPhdr) and appended to that band's buffer at frame.t_us
//   3. publish capture.state iff it differs from the last published state
// Invariant: a captured frame produces ONLY buffered bytes + events, never a bus dispatch.
//
// Bus events (ferrum::Value::Map; ints are int64):
//   capture.state {capturing:bool, band:int, channel:int, frames:int, bytes:int}
// band = armory::Band value (Ble=1, Wifi24=2); frames/bytes = the ACTIVE band's buffer.
//
// Bus commands (registered in start(); args are a Value::Map):
//   capture.start {band:int, channel:int}  T1 -> 0, or kBadArgs (400) if band not a Band value or
//                                             channel not 0..255; sets capturing/activeBand/channel
//   capture.stop  {}                       T1 -> 0; capturing=false, buffers kept
//   capture.hop   {on:bool}                T1 -> 0, or 400; records hop-vs-locked-channel flag
//                                             (sim: flag only; hardware phase acts on it)
//   capture.clear {}                       T1, Local only (else 403) -> 0; clears BOTH buffers
//   armory.pcap.export {format?:str}       T3 -> 0. KEYSTONE: executes ONLY when the Security-Vault
//                                             re-dispatches it as Source::Confirmed after
//                                             security.request + a Local security.confirm; a direct
//                                             dispatch is answered 202 by the bus and exports nothing.
//                                             Exports the ACTIVE band's buffer (band of the last
//                                             capture.start; Wifi24 by default). format is "pcap"
//                                             (default) or "pcapng"; anything else is 400 and exports
//                                             nothing. It travels as the args of security.request.
// Every capture.* command publishes one capture.state (also when nothing changed).
//
// Bus event: capture.exported {linktype:int (127 radiotap | 256 BLE LL PHDR), bytes:int, format:str,
//                              pcap:Bytes   (format "pcap": complete libpcap file, magic D4 C3 B2 A1)
//                              pcapng:Bytes (format "pcapng": complete pcapng file)}
//
// pcapng comments: the service remembers the label of each armory.detection by (addr, submode), except
// BleSurvey, which reports every device. At export a packet whose transmitter has labels gets the comment
// "TOTEM: <label>; <label>". The match is by address over the whole session, not by time. Labels are
// bounded (kMaxLabels, least recently seen evicted) and are dropped by capture.clear and start().

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/armory/detection.hpp"
#include "core/armory/observation.hpp"
#include "core/capture/capture_buffer.hpp"
#include "core/capture/capture_source.hpp"
#include "core/services/service.hpp"

namespace totem {

class CaptureService final : public Service {
public:
    // Command result for malformed/missing/out-of-range args (nothing is changed).
    static constexpr int kBadArgs = 400;
    static constexpr int kRejected = 403;

    explicit CaptureService(capture::ICaptureSource& source);

    const char* name() override { return "capture"; }
    // Stores bus + board, resets state and both buffers, registers capture.* handlers. Not capturing.
    void start(ServiceContext& ctx) override;

    void tick(uint64_t now_ms);

    bool capturing() const { return capturing_; }
    bool hopping() const { return hop_; }
    armory::Band activeBand() const { return band_; }
    uint8_t channel() const { return channel_; }
    // Buffer of the active band (Task 6 export).
    capture::CaptureBuffer& activeBuffer() { return band_ == armory::Band::Ble ? ble_ : wifi_; }
    capture::CaptureBuffer& wifiBuffer() { return wifi_; }
    capture::CaptureBuffer& bleBuffer() { return ble_; }
    ferrum::Bus* bus() const { return bus_; }

    // Labels remembered from armory.detection for pcapng packet comments (bounded).
    static constexpr size_t kMaxLabels = 128;
    size_t labelCount() const { return labels_.size(); }

private:
    void publishState_(bool force);
    void onDetection_(const ferrum::Event& e);
    std::string commentFor_(const armory::Mac& addr) const;

    capture::ICaptureSource& source_;
    ferrum::Bus* bus_ = nullptr;
    capture::CaptureBuffer wifi_;
    capture::CaptureBuffer ble_;
    bool capturing_ = false;
    bool hop_ = false;
    armory::Band band_ = armory::Band::Wifi24;
    uint8_t channel_ = 0;
    std::vector<capture::CapturedFrame> buf_;

    struct Label {
        armory::Mac addr{};
        armory::Submode submode{};
        std::string text;
        uint64_t seq = 0;  // recency, for eviction
    };
    std::vector<Label> labels_;
    uint64_t labelSeq_ = 0;
    ferrum::SubscriptionId detectionSub_ = 0;

    // Last published state, for change detection.
    bool havePublished_ = false;
    bool pubCapturing_ = false;
    armory::Band pubBand_ = armory::Band::Wifi24;
    uint8_t pubChannel_ = 0;
    size_t pubFrames_ = 0;
    size_t pubBytes_ = 0;
};

}  // namespace totem
