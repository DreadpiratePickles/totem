#pragma once
// Capture screen presentation model: whether passive PCAP capture is running, the active band /
// channel, the buffered frame + byte counts and whether an export has happened. Pure data + bus
// binding -- NO LVGL here (so the unit test links without a display). CaptureScreenLvgl renders;
// this type only decides WHAT to show.
//
// Binding (CaptureScreenModel::onEvent) -- it consumes the EXACT ferrum::Value::Map payloads
// CaptureService publishes (see core/services/capture_service.hpp; ints are int64):
//
//   topic "capture.state"     { "capturing": bool, "band": int, "channel": int,
//                               "frames": int, "bytes": int }
//       -> capturing / band / channel / frames / bytes (band = armory::Band: Ble=1, Wifi24=2;
//          frames/bytes describe the ACTIVE band's buffer).
//   topic "capture.exported"  { "linktype": int, "bytes": int, "pcap": Bytes }
//       -> exported = true; lastPcapBytes = bytes. The pcap blob itself is NOT retained (up to
//          2 MB); the model only needs to know that an export happened and how large it was.
//
// Unknown topics, non-map payloads, missing keys, type mismatches and negative / out-of-range
// values are ignored, leaving the model unchanged.
#include "core/bus/event.hpp"

namespace totem::ui {

struct CaptureView {
    bool capturing = false;
    int band = 0;     // armory::Band value: 1 = BLE, 2 = Wi-Fi 2.4 GHz (0 until the first state)
    int channel = 0;
    int frames = 0;   // frames buffered for the active band
    int bytes = 0;    // framed bytes buffered for the active band
    bool exported = false;
    int lastPcapBytes = 0;  // size of the most recent exported pcap file
};

// Subscribe onEvent to "capture.state" and "capture.exported"; read view() each frame.
class CaptureScreenModel {
public:
    void onEvent(const ferrum::Event& e);
    const CaptureView& view() const { return view_; }

private:
    CaptureView view_;
};

}  // namespace totem::ui
