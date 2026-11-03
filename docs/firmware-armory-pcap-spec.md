# TOTEM Armory II — PCAP Capture & Gated Export (Feature Spec)

**Status:** approved · **Layer:** feature spec, builds on the Armory (`docs/firmware-armory-spec.md`)
and the Security-Vault (`docs/firmware-security-vault-spec.md`).
**Precedents:** mesh / Armory / Wellness / Security-Vault — same simulator-first, service-on-the-bus shape.

This closes the **last OUI-Spy parity gap**. The Armory (PR #4) shipped every OUI-Spy *detection*
submode; this cycle adds OUI-Spy's **PCAP mode [4]** (passive 2.4 GHz Wi-Fi packet capture →
Wireshark-ready **pcap**, radiotap linktype 127) and the **BLE Sniff [6]** raw-advertising pcap
(LE-LL-with-PHDR, linktype 256). All simulator-first and TDD'd on the desktop — **no radio, no USB**.

> **The export is gated by the crown-hold latch.** Captured traffic is sensitive, and shipping it off
> the device is a data-exfil action, so `armory.pcap.export` is a **Tier-3** action: it executes ONLY
> through the Security-Vault's `security.request` → Local `security.confirm` latch (the same mechanism
> that gates `wellness.export`). This is the first feature built *on top of* the vault latch.

---

## 0. Scope

**In scope:**
1. A raw-frame **capture seam** `ICaptureSource` + `SimCaptureSource` (inject raw frame bytes +
   band/channel/rssi/timestamp) — distinct from the Armory's parsed `Observation`s.
2. A **pcap writer** (`PcapWriter`) — exact libpcap global + per-record headers, little-endian.
3. **Link-layer framers** — a minimal valid **radiotap** header (Wi-Fi, linktype 127) and a
   **BLE LE-LL PHDR** prefix (BLE, linktype 256), each documented to the byte.
4. A **rolling bounded `CaptureBuffer`** (a byte budget, evict-oldest — the "2 MB in-PSRAM session
   pcap") with `exportPcap()` producing a complete .pcap blob.
5. `CaptureService` — enable/disable capture, channel-lock vs hop, route captured frames → frame them
   → append to the buffer, emit `capture.*` status events, and expose `armory.pcap.export` as a
   **T3** action whose committed side effect emits the pcap blob (reached only via the vault latch).
6. Sim UI — a capture screen (capturing state, frame count, buffer bytes, channel, export-armed) wired
   into `main_sim`.

**Out of scope — deferred (see §7):** real promiscuous Wi-Fi/BLE radio drivers (hardware;
`HwCaptureSource` implements `ICaptureSource`), the USB-CDC transport that carries the exported blob,
the live web dashboard + vendor-colouring + chip filters (companion), 5 GHz (hardware can't).

---

## 1. Architecture & placement

Three-layer split. New code under `firmware/core/capture/` (LVGL-free, `totem_core`),
`firmware/core/services/capture_service.*`, `firmware/core/ui/capture_screen_*`. Reuses
`totem::armory::Band` (from `core/armory/observation.hpp`) and the Security-Vault latch (via the bus;
no direct call).

```
core/capture/
   captured_frame.hpp   CapturedFrame {Band, channel, rssi, t_us, bytes}
   capture_source.hpp   ICaptureSource (poll)                 [HAL seam, read-only]
   sim_capture_source.* inject + drain raw frames
   pcap_writer.*        libpcap global/record headers, linktypes, LE
   radiotap.*           minimal radiotap header (Wi-Fi, LINKTYPE_IEEE802_11_RADIOTAP=127)
   ble_ll_phdr.*        BLE LE-LL PHDR prefix (LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR=256)
   capture_buffer.*     rolling bounded store; count/bytes; exportPcap()
core/services/capture_service.*   enable/hop/lock; route+frame+buffer; capture.* ; T3 export via latch
core/ui/capture_screen_model.*    (core) capture.* -> view
core/ui/capture_screen_lvgl.*     (totem_ui) render
```

`CaptureService` takes `capture::ICaptureSource&` by reference (sim/caller owns it), like the other
services' HAL seams.

---

## 2. Capture vocabulary & seam

```cpp
namespace totem::capture {
using totem::armory::Band;   // Ble=1, Wifi24=2
struct CapturedFrame {
    Band band;
    uint8_t channel;          // Wi-Fi channel (1..14) or BLE adv channel (37/38/39)
    int8_t rssi;              // dBm
    uint64_t t_us;            // capture timestamp, microseconds (injected clock)
    std::vector<uint8_t> bytes;   // the raw link-layer frame (802.11 MPDU, or BLE LL PDU)
};
struct ICaptureSource {                                    // read-only: no transmit
    virtual void poll(std::vector<CapturedFrame>& out) = 0;  // append frames since last poll; non-blocking
    virtual ~ICaptureSource() = default;
};
class SimCaptureSource : public ICaptureSource {
public:
    void inject(const CapturedFrame&);
    void poll(std::vector<CapturedFrame>& out) override;     // FIFO drain
};
}
```

---

## 3. The pcap format (`pcap_writer.*`) — exact

**Global header** (24 bytes, little-endian): `magic=0xA1B2C3D4`, `version_major=2`, `version_minor=4`,
`thiszone=0`, `sigfigs=0`, `snaplen=65535`, `network=<linktype>`.
**Per-record header** (16 bytes, LE): `ts_sec`, `ts_usec`, `incl_len`, `orig_len`, followed by
`incl_len` bytes of packet data. `incl_len==orig_len` here (no truncation below snaplen).
`PcapWriter` API:
```cpp
class PcapWriter {
public:
    explicit PcapWriter(uint32_t linktype);           // 127 radiotap, or 256 BLE LE-LL PHDR
    void append(uint64_t t_us, const std::vector<uint8_t>& packet);  // one record (ts split sec/usec)
    const std::vector<uint8_t>& bytes() const;        // global header + all records
    size_t recordCount() const;
};
```
Byte-exactness is the whole point — tests assert the magic, the field offsets, and that a known
packet round-trips (parse the record header back, recover the bytes).

## 4. Link-layer framers

- **radiotap** (`radiotap.*`, Wi-Fi): a minimal, valid radiotap header — `it_version=0`, `it_pad=0`,
  `it_len`, a small `it_present` bitmap covering TSFT/Flags/Channel/dBm-antsignal (document the exact
  fields + order + alignment), then the 802.11 frame bytes. `std::vector<uint8_t>
  wrapRadiotap(const CapturedFrame&)`.
- **BLE LE-LL PHDR** (`ble_ll_phdr.*`): the 10-byte Wireshark PHDR (RF channel, signal dBm, noise,
  access-address offenses, reference access address, flags — document each field), then the BLE LL PDU
  bytes. `std::vector<uint8_t> wrapBleLlPhdr(const CapturedFrame&)`.

Both wrappers bounds-safe and deterministic; document the exact layout so a reviewer can verify
against the radiotap / LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR specs.

## 5. CaptureBuffer (rolling, bounded)

```cpp
class CaptureBuffer {
public:
    explicit CaptureBuffer(size_t maxBytes = 2u*1024*1024);  // ~2 MB session budget
    void append(uint64_t t_us, uint32_t linktype, std::vector<uint8_t> framedPacket);  // evict oldest to fit
    size_t frameCount() const; size_t byteCount() const;
    std::vector<uint8_t> exportPcap() const;   // a complete .pcap for the stored frames (one linktype)
    void clear();
};
```
Holds framed packets (already radiotap/PHDR-wrapped) + their timestamps, bounded by `maxBytes`
(evict oldest whole records to make room; never store a partial record). A buffer is one linktype at a
time (document: Wi-Fi capture and BLE capture use separate buffers / the active mode sets the linktype).
`exportPcap()` prepends the global header for its linktype.

## 6. CaptureService, export gating, UI

### 6.1 CaptureService (`capture_service.*`)
`class totem::CaptureService : public Service`, constructed `CaptureService(capture::ICaptureSource&)`;
`name()=="capture"`. `start(ctx)`: store bus+board; own the buffer(s). Commands:
| Command | Tier | Effect |
|---|---|---|
| `capture.start` `{band:int, channel:int}` | T1 | begin capturing on a band (+ locked channel); emit `capture.state` |
| `capture.stop` `{}` | T1 | stop; keep the buffer |
| `capture.hop` `{on:bool}` | T1 | channel-hop mode vs locked channel (document: hop cycles channels) |
| `capture.clear` `{}` | T1 | clear the buffer; emit `capture.state {frames:0,bytes:0}` |
| `armory.pcap.export` `{}` | **T3** | **gated by the vault latch**: on commit (Source::Confirmed), emit `capture.exported {linktype:int, bytes:int, pcap:Bytes}` with the full .pcap blob |

`tick(uint64_t now_ms)`: `source_.poll(buf)`; for each `CapturedFrame`, if capturing and the frame's
band matches the active mode, wrap it (radiotap for Wi-Fi, PHDR for BLE) and `buffer_.append(...)`;
periodically emit `capture.state {capturing, band, channel, frames, bytes}` on change.
**The export never auto-runs:** `armory.pcap.export` is registered **T3**, so a direct dispatch gets
`202`; it executes only when the Security-Vault re-dispatches it as `Source::Confirmed` after a Local
crown-hold (`security.request {action:"armory.pcap.export"}` → `security.confirm`). Its committed side
effect is the `capture.exported` event carrying the pcap blob. A received frame can never dispatch a
command (same invariant as the other services).

### 6.2 Events (`ferrum::Value::Map`; ints int64; pcap as a byte-string)
- `capture.state` → `{capturing:bool, band:int, channel:int, frames:int, bytes:int}`
- `capture.exported` → `{linktype:int, bytes:int, pcap:Bytes}` (emitted only post-latch-commit)

### 6.3 Sim UI (`capture_screen_model.*`, `capture_screen_lvgl.*`)
`capture_screen_model.*` LVGL-free + unit-tested; LVGL render verified by running the sim.
`struct CaptureView { bool capturing; int band; int channel; int frames; int bytes; bool exported;
int lastPcapBytes; };` `CaptureScreenModel::onEvent` folds `capture.state`/`capture.exported`.
`CaptureScreenLvgl` renders with tokens (brass when capturing; a buffer-fill bar vs the 2 MB budget;
an "EXPORT: hold crown" hint that routes through the vault). `main_sim`: construct `SimCaptureSource`
+ `CaptureService`, register + tick; demo keys — start Wi-Fi capture, inject a frame, start BLE
capture, request+confirm export (via the vault), clear; extend the `t` screen-cycle. README updated.

---

## 7. Deferred (explicit)

| Deferred | Why | Where |
|---|---|---|
| Real promiscuous Wi-Fi/BLE capture drivers | needs hardware | Phase 1/2 (`HwCaptureSource`) |
| USB-CDC transport for the exported blob | needs hardware USB | hardware phase (the `capture.exported` event is the seam) |
| Live web dashboard, vendor-colouring, chip filters | companion-side | web-companion spec |
| Real radiotap/PHDR fidelity (full field set, FCS) | minimal valid headers suffice for the sim | hardware phase |
| 5 GHz capture | ESP32-S3 is 2.4 GHz only | not planned |

---

## 8. Testing strategy

Host-side, TDD, no radio/USB.
- `PcapWriter`: byte-exact global + record headers (magic/version/linktype/snaplen; ts split; incl/orig
  len); a known packet round-trips; multiple records concatenate correctly.
- radiotap / PHDR framers: documented field layout, bounds-safe, deterministic; a wrapped frame begins
  with a valid header and ends with the original bytes.
- `CaptureBuffer`: append grows count/bytes; eviction holds the byte budget (oldest whole records
  dropped, never a partial); `exportPcap()` emits a valid pcap for the retained frames; clear resets.
- `CaptureService`: start/stop/hop/clear; only matching-band frames captured while capturing; event
  shapes; **export is T3** (direct dispatch → 202) and runs ONLY via a Source::Confirmed re-dispatch,
  emitting `capture.exported` with a valid pcap blob; no frame→dispatch path.
- **Keystone integration:** with a real SecurityService + CaptureService on one bus — capture frames,
  then `security.request{armory.pcap.export}` → Local `security.confirm` → `capture.exported` fires
  with the pcap; an External confirm / timeout / no-latch direct dispatch → no export.
- UI model: builds the view from the real `capture.*` payloads.

**Gate:** `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest` all green (all prior +
capture); `totem_sim` builds and runs.

---

## 9. Interfaces this spec commits to

- `capture::ICaptureSource` (poll, read-only) + `CapturedFrame`.
- `PcapWriter` (linktype global header, record append, exact bytes), `wrapRadiotap` / `wrapBleLlPhdr`.
- `CaptureBuffer` (bounded rolling, exportPcap).
- `CaptureService(ICaptureSource&)` — commands §6.1, events §6.2; `armory.pcap.export` is a **T3**
  action that executes only through the Security-Vault crown-hold latch.
