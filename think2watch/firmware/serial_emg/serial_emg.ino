/*
 * think2watch serial EMG streamer.
 * Works on any Arduino-compatible board with a USB serial port (UNO R3/R4, Nano, ESP32, STM32...).
 * Samples N_CH analog pins at FS Hz and streams fixed-size binary frames.
 *
 * Wiring (MyoWare 2.0, powered from the board's 3.3 V so its outputs stay inside the ADC range):
 *   MyoWare ENV  -> A0      (rectified + smoothed envelope; best for a first gesture test)
 *   MyoWare RAW  -> A1      (optional; set N_CH 2 and add A1 below)
 *   MyoWare +    -> 3V3,  MyoWare -  -> GND
 *
 * Frame layout, little-endian, matches think2watch.emg.sources.FrameParser:
 *   'E' 'M'                 magic
 *   u8   nch                channels per sample
 *   u8   nsamp              samples in this frame
 *   u32  seq                frame counter (the host counts gaps as dropped frames)
 *   u16  data[nsamp*nch]    ADC counts, sample-major, channel-interleaved
 *   u8   checksum           XOR of all data bytes
 *
 * Host: --source serial:/dev/ttyACM0:500000
 * Send 'T' for human-readable CSV lines (debugging), 'B' to go back to binary frames.
 */

#define FS        1000        // samples per second per channel
#define N_CH      1
#define NSAMP     32          // samples per frame (32 ms of data at 1 kHz)
#define BAUD      500000
#define ADC_BITS  12          // ignored on AVR (fixed 10-bit)

const uint8_t PINS[N_CH] = { A0 };

static uint16_t buf[NSAMP * N_CH];
static uint32_t seq = 0;
static uint16_t idx = 0;
static bool textMode = false;
static uint32_t nextMicros;
const uint32_t PERIOD_US = 1000000UL / FS;

void setup() {
  Serial.begin(BAUD);
#if !defined(__AVR__)
  analogReadResolution(ADC_BITS);
#endif
  nextMicros = micros() + PERIOD_US;
}

static void sendFrame() {
  uint8_t hdr[8] = { 'E', 'M', N_CH, NSAMP,
                     (uint8_t)seq, (uint8_t)(seq >> 8), (uint8_t)(seq >> 16), (uint8_t)(seq >> 24) };
  const uint8_t* p = (const uint8_t*)buf;
  uint8_t chk = 0;
  for (uint16_t i = 0; i < sizeof(buf); i++) chk ^= p[i];
  Serial.write(hdr, sizeof(hdr));
  Serial.write(p, sizeof(buf));
  Serial.write(chk);
  seq++;
}

void loop() {
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'T') textMode = true;
    else if (c == 'B') { textMode = false; idx = 0; }
  }
  while ((int32_t)(micros() - nextMicros) < 0) { /* wait for the next sample slot */ }
  nextMicros += PERIOD_US;

  for (uint8_t ch = 0; ch < N_CH; ch++) buf[idx * N_CH + ch] = analogRead(PINS[ch]);

  if (textMode) {
    Serial.print(millis());
    for (uint8_t ch = 0; ch < N_CH; ch++) { Serial.print(','); Serial.print(buf[idx * N_CH + ch]); }
    Serial.println();
  }
  if (++idx >= NSAMP) {
    if (!textMode) sendFrame();
    idx = 0;
  }
}
