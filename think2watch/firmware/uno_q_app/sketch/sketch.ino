/*
 * think2watch - Arduino UNO Q microcontroller side (App Lab sketch).
 *
 * Samples the MyoWare on A0 (and more channels if N_CH > 1) at FS Hz and pushes binary frames to
 * the Python side with Bridge.notify("emg_frame", bytes). Frame layout is identical to
 * firmware/serial_emg (think2watch.emg.sources.FrameParser), so the host code is shared.
 *
 * Link facts (Bridge API reference): Serial1 <-> /dev/ttyHS1 at 115200 bps, 256-byte maximum per
 * message from the sketch, oversize notifications are dropped. SAMPLES_PER_FRAME is sized so one
 * frame stays well under that: 8-byte header + 2*N_CH*SAMPLES_PER_FRAME + 1.
 *
 * Wiring (MyoWare 2.0 powered from 3.3 V so its outputs stay inside the ADC range):
 *   ENV -> A0, (RAW -> A1 if N_CH 2), + -> 3V3, - -> GND
 */
#include "Arduino_RouterBridge.h"
#include <vector>

#define FS                 1000
#define N_CH               1
#define SAMPLES_PER_FRAME  (64 / N_CH)      // 1 ch: 64 samples = 137-byte frame, ~16 frames/s
#define ADC_BITS           14        // UNO Q MCU ADC is 14-bit (tech specs)

static const uint8_t PINS[N_CH] = { A0 };

static std::vector<uint8_t> frame(8 + 2 * N_CH * SAMPLES_PER_FRAME + 1);
static uint32_t seq = 0;
static uint16_t idx = 0;
static volatile bool streaming = true;
static volatile uint32_t periodUs = 1000000UL / FS;
static uint32_t nextMicros;

// Python -> MCU control (provided functions must stay short; no Bridge.call/Monitor inside).
void emg_start(int fs, int nch) {
  if (fs > 0) periodUs = 1000000UL / (uint32_t)fs;
  streaming = true;
  idx = 0;
}
void emg_stop() { streaming = false; }

void setup() {
  Bridge.begin();
  Monitor.begin();
#if !defined(__AVR__)
  analogReadResolution(ADC_BITS);
#endif
  Bridge.provide("emg_start", emg_start);
  Bridge.provide("emg_stop", emg_stop);
  frame[0] = 'E'; frame[1] = 'M'; frame[2] = N_CH; frame[3] = SAMPLES_PER_FRAME;
  nextMicros = micros() + periodUs;
  Monitor.println("think2watch emg streamer ready");
}

static void sendFrame() {
  frame[4] = (uint8_t)seq; frame[5] = (uint8_t)(seq >> 8); frame[6] = (uint8_t)(seq >> 16); frame[7] = (uint8_t)(seq >> 24);
  uint8_t chk = 0;
  for (size_t i = 8; i < frame.size() - 1; i++) chk ^= frame[i];
  frame[frame.size() - 1] = chk;
  Bridge.notify("emg_frame", frame);     // fire-and-forget; Python counts gaps in seq as drops
  seq++;
}

void loop() {
  if (!streaming) { delay(5); nextMicros = micros() + periodUs; return; }
  while ((int32_t)(micros() - nextMicros) < 0) { /* wait for the sample slot */ }
  nextMicros += periodUs;
  for (uint8_t ch = 0; ch < N_CH; ch++) {
    uint16_t v = analogRead(PINS[ch]);
    size_t o = 8 + 2 * (idx * N_CH + ch);
    frame[o] = (uint8_t)v; frame[o + 1] = (uint8_t)(v >> 8);     // little-endian uint16
  }
  if (++idx >= SAMPLES_PER_FRAME) { sendFrame(); idx = 0; }
}
