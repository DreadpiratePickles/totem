# TOTEM Armory II — PCAP Capture & Gated Export Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development to
> implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build the simulator slice of OUI-Spy's PCAP capture — a raw-frame capture seam, a byte-exact
libpcap writer, radiotap / BLE-LE-LL-PHDR framers, a rolling bounded buffer, and a CaptureService
whose off-device export is a Tier-3 action gated by the Security-Vault crown-hold latch.

**Architecture:** `ICaptureSource` yields raw `CapturedFrame`s; `CaptureService` frames each (radiotap
for Wi-Fi, LE-LL PHDR for BLE) into a rolling `CaptureBuffer`; `PcapWriter` renders a Wireshark-ready
.pcap; `armory.pcap.export` (T3) emits the blob ONLY after `security.request`→Local `security.confirm`.

**Tech Stack:** C++20, host build (no ESP-IDF), standard library only in `totem_core`; LVGL/SDL2 only
in `totem_ui`/`main_sim`. GoogleTest. Builds on Phase 0 + the Armory (`totem::armory::Band`) + the
Security-Vault latch (`security.request`/`.confirm`, `ferrum::Source::Confirmed`).

**Spec:** `docs/firmware-armory-pcap-spec.md`

## Global Constraints

- C++20, host, no ESP-IDF. Namespaces: `totem::capture` (core), `totem` (service), `totem::ui`.
  Reuse `totem::armory::Band`. `totem_core` stays LVGL-free (core + `capture_service.*` +
  `capture_screen_model.*` no LVGL; LVGL only in `capture_screen_lvgl.*` + `main_sim.cpp`).
- Services never call each other directly — only via `ferrum::Bus`. Read-only capture: `ICaptureSource`
  has `poll` only (no transmit). Time injected (`t_us` / `now_ms`); no wall clock in logic under test.
- pcap + framers are **byte-exact and little-endian**; document every header field + offset.
- **Export is privileged:** `armory.pcap.export` is **T3** and never auto-runs — it executes only via
  the vault's `Source::Confirmed` re-dispatch after a Local crown-hold. A captured frame never
  dispatches a command.
- Full gate (from firmware/): `cmake -B build -DTOTEM_TESTS=ON && cmake --build build && ctest
  --test-dir build --output-on-failure` (all prior + capture green); `totem_sim` builds. Build dir
  `firmware/build`; `git add` new files before commit. (MeshServiceTx.NoAckRetriesThenFails is a known
  pre-existing flake; if it alone flaps, rerun isolated.)

## Review Focus

- **pcap byte-exactness** → magic 0xA1B2C3D4, version 2.4, correct linktype/snaplen, LE field order,
  ts split into sec/usec, incl_len==orig_len; a known packet round-trips. *(Task 2.)*
- **Framer bounds-safety + layout** → radiotap/PHDR headers match the documented layout, never
  over-read the input, and the wrapped output ends with the original frame bytes. *(Task 3.)*
- **Buffer eviction** → the rolling buffer holds its byte budget by dropping oldest WHOLE records,
  never a partial record; export stays a valid pcap after eviction. *(Task 4.)*
- **Latch-gated export** → `armory.pcap.export` direct-dispatch → 202; it emits the pcap ONLY via a
  Source::Confirmed re-dispatch after a Local confirm; External confirm / timeout → no export. *(Task 6.)*
- **Band-match capture** → only frames whose band matches the active capture mode are buffered while
  capturing; stop/clear behave. *(Task 5.)*

---

### Task 1: CapturedFrame + ICaptureSource + SimCaptureSource

**Files:** Create `firmware/core/capture/captured_frame.hpp`, `capture_source.hpp`,
`sim_capture_source.{hpp,cpp}`; modify both CMake lists; Test
`firmware/tests/capture/test_sim_capture_source.cpp`. **Consume:** `core/armory/observation.hpp`
(`totem::armory::Band`).

**Produce (exact):** `namespace totem::capture { using totem::armory::Band; struct CapturedFrame
{ Band band; uint8_t channel; int8_t rssi; uint64_t t_us; std::vector<uint8_t> bytes; };
struct ICaptureSource { virtual void poll(std::vector<CapturedFrame>&)=0; virtual ~ICaptureSource()=
default; }; class SimCaptureSource : public ICaptureSource { void inject(const CapturedFrame&); void
poll(std::vector<CapturedFrame>&) override; }; }` — FIFO: `poll` appends all queued frames in order
and clears; no transmit.

- [ ] **Step 1: Failing test** — `TEST(SimCaptureSource, InjectsAndDrainsFifo)`: inject a Wifi24 and a
  Ble frame; poll returns both in order with fields intact; second poll empty.
- [ ] **Step 2–4:** fail → implement + CMake wiring → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(capture): CapturedFrame + ICaptureSource + SimCaptureSource"`

---

### Task 2: PcapWriter (byte-exact libpcap)

**Files:** Create `firmware/core/capture/pcap_writer.{hpp,cpp}`; CMake; Test
`firmware/tests/capture/test_pcap_writer.cpp`.

**Produce:** `class PcapWriter { explicit PcapWriter(uint32_t linktype); void append(uint64_t t_us,
const std::vector<uint8_t>& packet); const std::vector<uint8_t>& bytes() const; size_t recordCount()
const; };` Global header (24B LE): magic `0xA1B2C3D4`, ver 2.4, thiszone 0, sigfigs 0, snaplen 65535,
network=linktype. Record header (16B LE): ts_sec=`t_us/1000000`, ts_usec=`t_us%1000000`, incl_len=
orig_len=packet.size(), then the bytes. Document linktype constants: `kRadiotap=127`, `kBleLlPhdr=256`.

- [ ] **Step 1: Failing tests** — `TEST(PcapWriter, GlobalHeaderBytesExact)`: assert the 24 header
  bytes (magic LE `D4 C3 B2 A1`, version 2/4, snaplen 65535, network==linktype). `TEST(PcapWriter,
  RecordRoundTrips)`: append a known packet at a known t_us; parse the record header back → ts split
  correct, incl_len==orig_len==size, recovered bytes equal the input; recordCount()==1. `TEST(PcapWriter,
  MultipleRecordsConcatenate)`.
- [ ] **Step 2–4:** fail → implement (hand-assemble LE ints) → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(capture): byte-exact PcapWriter (libpcap global+record headers)"`

---

### Task 3: radiotap + BLE LE-LL PHDR framers

**Files:** Create `firmware/core/capture/radiotap.{hpp,cpp}`, `ble_ll_phdr.{hpp,cpp}`; CMake; Test
`firmware/tests/capture/test_framers.cpp`. **Consume:** Task 1 (`CapturedFrame`).

**Produce:** `std::vector<uint8_t> wrapRadiotap(const CapturedFrame&);` — a minimal valid radiotap
header: `it_version=0`, `it_pad=0`, `it_len` (LE, = header length), `it_present` bitmap with
Flags(bit1)+Channel(bit3)+dBm-antsignal(bit5) [document exact bits/order/alignment], the field bytes
(channel freq from `channel`, signal from `rssi`), then `frame.bytes`. `std::vector<uint8_t>
wrapBleLlPhdr(const CapturedFrame&);` — the 10-byte Wireshark PHDR (RF channel, signal dBm, noise=0,
AA-offenses=0, ref access address, flags LE) [document each field], then `frame.bytes`. Both
bounds-safe; output ends with the original frame bytes.

- [ ] **Step 1: Failing tests** — `TEST(Radiotap, HeaderLayoutAndTrailingFrame)`: wrap a known Wifi
  frame → it_version==0, it_len matches the header prefix length, the present bitmap has the documented
  bits, and the wrapped bytes end with the original frame. `TEST(BleLlPhdr, TenBytePrefixThenFrame)`:
  wrap a known BLE frame → 10-byte PHDR with the documented channel/signal, then the original bytes.
  `TEST(Framers, EmptyFrameIsSafe)`: a 0-byte `bytes` → a valid header + no trailing, no crash.
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(capture): radiotap + BLE LE-LL PHDR link-layer framers"`

---

### Task 4: CaptureBuffer (rolling bounded + exportPcap)

**Files:** Create `firmware/core/capture/capture_buffer.{hpp,cpp}`; CMake; Test
`firmware/tests/capture/test_capture_buffer.cpp`. **Consume:** Task 2 (`PcapWriter`).

**Produce:** `class CaptureBuffer { explicit CaptureBuffer(uint32_t linktype, size_t maxBytes =
2u*1024*1024); void append(uint64_t t_us, std::vector<uint8_t> framedPacket); size_t frameCount()
const; size_t byteCount() const; std::vector<uint8_t> exportPcap() const; void clear(); };` Stores
(t_us, framedPacket) records; `byteCount()` is the sum of framed-packet sizes. `append` evicts OLDEST
whole records until the new one fits within `maxBytes` (never store a partial; a single record larger
than maxBytes is dropped — document). `exportPcap()` runs a `PcapWriter(linktype)` over the retained
records in order → a complete .pcap. `clear()` empties.

- [ ] **Step 1: Failing tests** — `AppendGrowsCountAndBytes`; `EvictsOldestToHoldBudget` (small
  maxBytes; append past it → oldest records dropped, byteCount()<=maxBytes, newest retained, never a
  partial); `ExportIsValidPcapForRetained` (exportPcap begins with the global header for the linktype
  and contains exactly the retained records in order — reuse PcapWriter parsing from Task 2's test
  helper or re-derive); `Clear`.
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(capture): rolling bounded CaptureBuffer + exportPcap"`

---

### Task 5: CaptureService — capture control + routing + state events

**Files:** Create `firmware/core/services/capture_service.{hpp,cpp}`; CMake (+core,+test); Test
`firmware/tests/services/test_capture_service.cpp`. **Consume:** Phase-0 `Service`/`ServiceContext`,
`boards/sim/sim_board.*`, Tasks 1–4, `totem::armory::Band`. Read `core/services/armory_service.cpp`
for the Service/publish/arg-decode/tier pattern and MATCH it.

**Produce:** `class totem::CaptureService : public Service`, constructed `CaptureService(capture::
ICaptureSource&)`; `name()=="capture"`. `start(ctx)` stores bus+board; owns a Wi-Fi `CaptureBuffer`
(linktype 127) and a BLE `CaptureBuffer` (linktype 256). Registers `capture.start {band,channel}` (T1),
`capture.stop {}` (T1), `capture.hop {on:bool}` (T1), `capture.clear {}` (T1). `tick(now_ms)`:
`source_.poll(buf)`; while capturing, for each frame whose band == the active band, wrap it (radiotap
for Wifi24, PHDR for Ble) and append to that band's buffer; emit `capture.state {capturing,band,
channel,frames,bytes}` on change. (The export command is Task 6.) Defensive arg decode (bad → 400).

- [ ] **Step 1: Failing tests** (recording bus subscriber + SimBoard) — `StartCapturesMatchingBand`
  (capture.start Wifi24; inject a Wifi frame + a Ble frame; tick → only the Wifi frame buffered, a
  capture.state event with frames==1); `StopHalts` (stop → injected frames not buffered);
  `ClearEmpties` (clear → frames 0 / bytes 0 event); `BadArgsRejected`.
- [ ] **Step 2–4:** fail → implement → pass + full suite.
- [ ] **Step 5: Commit** — `git commit -m "feat(capture): CaptureService control + routing + state events"`

---

### Task 6: CaptureService — latch-gated `armory.pcap.export` (keystone)

**Files:** Modify `firmware/core/services/capture_service.{hpp,cpp}`; Test
`firmware/tests/services/test_capture_export.cpp`. **Consume:** Task 5, the Security-Vault
(`security_service.hpp`, `security.request`/`.confirm`), `ferrum::Source::Confirmed`.

**Produce:** register `armory.pcap.export {}` at **Tier::T3**. Its handler emits `capture.exported
{linktype:int, bytes:int, pcap:Bytes}` with the active buffer's `exportPcap()` blob (document which
buffer: the last-active band, or Wifi then BLE — pick + document). Because it is T3, a direct dispatch
returns 202 and emits nothing; it runs only when the SecurityService re-dispatches it as
`Source::Confirmed` after a Local `security.confirm`.

- [ ] **Step 1: Failing tests (KEYSTONE)** — build BOTH a real `SecurityService` and a `CaptureService`
  on one `ferrum::Bus` (SecurityService registers security.wrist/request/confirm; CaptureService
  registers armory.pcap.export @T3). Capture a frame (capture.start + inject + tick).
  `TEST(CaptureExport, DirectDispatchChallenges)`: dispatch `armory.pcap.export` directly (T3) → 202,
  no `capture.exported`.
  `TEST(CaptureExport, ExportsOnlyViaLatch)`: `security.wrist{present:true}` →
  `security.request{action:"armory.pcap.export"}` → `security.confirm{token}` Source::Local → a
  `capture.exported` event fires with a non-empty pcap blob whose first 4 bytes are the pcap magic.
  `TEST(CaptureExport, ExternalConfirmNoExport)`: same but confirm as Source::External → no
  `capture.exported`. `TEST(CaptureExport, TimeoutNoExport)`: request then expire → no export.
- [ ] **Step 2–4:** fail → implement → pass + full suite. Confirm no capture-frame→dispatch path.
- [ ] **Step 5: Commit** — `git commit -m "feat(capture): latch-gated armory.pcap.export (keystone)"`

---

### Task 7: Sim UI — capture screen + wiring

**Files:** Create `firmware/core/ui/capture_screen_model.{hpp,cpp}` (LVGL-free, totem_core),
`capture_screen_lvgl.{hpp,cpp}` (totem_ui); modify `app/main_sim.cpp`, `firmware/CMakeLists.txt`,
`firmware/tests/CMakeLists.txt`, `firmware/README.md`; Test `firmware/tests/ui/test_capture_screen_model.cpp`.
**Consume:** `capture.*` events (Tasks 5–6 — read `capture_service.cpp` for exact shapes),
`CaptureService` + `SecurityService` (for the export demo). Follow armory/security screen precedent +
`tokens.hpp`.

**Produce:** `struct CaptureView { bool capturing; int band; int channel; int frames; int bytes; bool
exported; int lastPcapBytes; };` `class CaptureScreenModel { void onEvent(const ferrum::Event&); const
CaptureView& view() const; };` folding `capture.state`/`capture.exported`. `CaptureScreenLvgl`: brass
when capturing, a buffer-fill bar vs the 2 MB budget, frame count, an "EXPORT: hold crown" hint.
`main_sim`: construct `SimCaptureSource` + `CaptureService`, register + tick; demo keys — start Wi-Fi
capture, inject a frame, start BLE capture, request+confirm export via the vault, clear; extend the
`t` screen-cycle to include capture. README updated. Model + test LVGL-free.

- [ ] **Step 1: Failing test** (model only, NO LVGL) — `TEST(CaptureScreenModel, BuildsViewFromBusEvents)`:
  publish `capture.state {capturing:true, band:2, channel:6, frames:3, bytes:900}` + `capture.exported
  {linktype:127, bytes:1024, pcap:...}` using the SAME shapes the service emits → assert view().capturing,
  frames==3, exported, lastPcapBytes==1024.
- [ ] **Step 2: Run; verify fail** — `ctest --test-dir build -R CaptureScreenModel`.
- [ ] **Step 3: Implement** the model (match exact Map keys), `CaptureScreenLvgl`, main_sim wiring.
  Keep model + test LVGL-free.
- [ ] **Step 4:** tests pass, full suite, then build `totem_sim` headless under `SDL_VIDEODRIVER=dummy`
  (clean start/exit; note visual not eyeballed).
- [ ] **Step 5: Commit** — `git commit -m "feat(capture): sim capture screen + demo keys + wiring"`

---

## Interface summary (consistency check)

- `CapturedFrame` + `ICaptureSource` (Task 1) → consumed by CaptureService (Task 5).
- `PcapWriter` (Task 2) → used by `CaptureBuffer::exportPcap` (Task 4).
- `wrapRadiotap`/`wrapBleLlPhdr` (Task 3) → used by CaptureService framing (Task 5).
- `capture.state`/`capture.exported` shapes (Tasks 5–6) → consumed by the UI model (Task 7).
- `armory.pcap.export` (T3, Task 6) executes only via the Security-Vault crown-hold latch.
