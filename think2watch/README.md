# think2watch

**Forearm sEMG → gesture → word/command → watch**, through a System-1 / System-2 decision engine
and a Ferrum-style device bridge. Runs today on synthetic signals; drops onto a MyoWare 2.0 on an
Arduino UNO Q (or any USB Arduino) when the parts arrive.

```
 MyoWare 2.0 ──A0──► MCU samples 1 kHz ──frames──► host
                                                     │
   SampleSource ─► SegmentDetector ─► segment_features ─► GestureClassifier ─► p(gesture)
   sim/csv/serial/bridge  burst on/off   7 TD + 4 shape     sklearn               │
                                                                                  ▼
   watch ◄── FerrumBridge ◄── DecisionEngine ◄── SequenceDecoder ◄── GestureEvent
   (ferrum)  mock/stdout/     execute ≥0.80        beam search over
             serial/http      confirm ≥0.55        the vocabulary
                              else System 2
                    System 1: ArgmaxBackend | LayaBackend     System 2: ClaudeSystem2 (optional)
```

## What this is, honestly

* **"Think to your watch" means decoding motor intent, not thoughts.** A forearm or wrist sEMG
  sensor sees motor-unit activity for finger and wrist movements, including very small ones. That
  is exactly what Meta's wristband decodes in its 2025 *Nature* paper (handwriting at ~21 words per
  minute, generic models across people). Silent speech needs electrodes on the face and throat.
  Everything here decodes hand gestures and maps them to words and commands.
* **One MyoWare channel buys a small, reliable vocabulary, not a keyboard.** Realistic for one
  channel: 4–6 distinguishable gestures. The default vocabulary turns 5 gestures into 19 commands:
  one gesture + pause = a UI action, two gestures in a row = a word or an app action. More channels
  (your board has 6 analog inputs) grow the gesture set; a 16-channel band plus a sequence model is
  the path to text (see *Scaling*).
* **The synthetic signals prove plumbing, not people.** `think2watch.emg.sim` invents gesture
  signatures so the whole chain can be exercised and tested without hardware. Simulated accuracy
  says nothing about a person's arm. The record → train → live loop on real data is the test that
  matters.

## Quickstart (no hardware)

```bash
pip install -e ".[dev]"
python -m pytest -q                 # 32 tests: features, detector, protocol, engine, bridges, end-to-end
python -m think2watch.cli.demo      # trains on simulated bursts, decodes 30 scripted commands
python -m think2watch.cli.demo --channels 2 --verbose --n-test 12
```

The demo prints every detected burst, every decision (`execute`, `confirm_request`, `confirmed`,
`rejected`, `ignored`) with its confidence and rationale, and a table of expected vs decoded
commands. The scripted "user" never answers a confirm request, so when the simulated classifier is
unsure (some seeds, more so with `--channels 2`) the engine asks instead of acting and the demo counts
that as a miss; the summary line shows how many confirm requests there were. On the host used to
build this, the whole per-burst path (features + classifier) takes
about 0.5 ms and the engine about 0.01 ms per event, so latency is dominated by the signal itself:
burst end + 150 ms merge gap, plus a 900 ms pause for single-gesture commands.

## Quickstart (hardware)

### Path A: USB Arduino (UNO R3/R4, Nano, ESP32) — fastest first test

1. Flash `firmware/serial_emg/serial_emg.ino`. Wire MyoWare **ENV → A0, + → 3V3, − → GND**.
2. Record each gesture (relax for the 1 s calibration, then follow the `GO` prompts):
   ```bash
   python -m think2watch.cli.record --source serial:/dev/ttyACM0:500000 --label fist   --reps 20
   python -m think2watch.cli.record --source serial:/dev/ttyACM0:500000 --label flex   --reps 20
   python -m think2watch.cli.record --source serial:/dev/ttyACM0:500000 --label extend --reps 20
   python -m think2watch.cli.record --source serial:/dev/ttyACM0:500000 --label pinch  --reps 20
   python -m think2watch.cli.record --source serial:/dev/ttyACM0:500000 --label double --reps 20
   ```
3. Train and read the confusion matrix. Merge or drop gestures that confuse each other, re-record.
   ```bash
   python -m think2watch.cli.train --data data/raw --out models/gesture.joblib
   ```
4. Live, with commands printed as JSON (swap `--bridge` for the watch later):
   ```bash
   python -m think2watch.cli.live --source serial:/dev/ttyACM0:500000 --model models/gesture.joblib --bridge stdout
   ```

### Path B: Arduino UNO Q (App Lab)

The UNO Q's MCU is not a USB serial device; the sketch pushes frames to the Linux side over the
App Lab **Bridge** (`Bridge.notify("emg_frame", bytes)`), and the pipeline runs on the board.
`firmware/uno_q_app/` holds the sketch, the `python/main.py`, and install steps. Bridge facts used
in the design come from the official Bridge API reference: 115200 bps link, 256-byte message cap,
`bytes ↔ std::vector<uint8_t>`. The MCU ADC is 14-bit on six inputs; MCU I/O is 3.3 V.

## How the decision engine works

**Gesture layer.** `SegmentDetector` watches a 50 ms moving-RMS envelope with hysteresis (onset at
4× resting RMS, offset at 2×) and a 150 ms merge gap, so a double tap is one burst and a held
contraction (> 1.5 s) is dropped rather than decoded. Each burst becomes an 11-dimensional feature
vector (MAV, RMS, WL, ZC, SSC, WAMP, VAR per channel + duration, peak/mean ratio, time-to-peak,
pulse count) and a probability over gestures from a scikit-learn pipeline (`logreg` default;
`rf`, `svm` available).

**Sequence layer.** `SequenceDecoder` runs a small beam search over gesture sequences against the
vocabulary. A sequence closes when the codebook has no longer entry (two-gesture words resolve
instantly) or after `sequence_timeout_ms` (900 ms) of silence. Timers hold while the muscle is
active, so slow second gestures do not get cut off. Probability mass that resolves to no command
lowers confidence instead of disappearing.

**System 1** (`System1Backend.decide`) turns candidates into one command with a calibrated
confidence, fast and on-device:

* `ArgmaxBackend`: decoder probability × context prior (e.g. on the notification screen,
  `dismiss` and `yes/no/later` are boosted), renormalised. No dependencies.
* `LayaBackend`: the same fusion, but the context judgement comes from
  [Laya](https://github.com/NandhaKishorM/laya), Convai Innovations' non-autoregressive decision
  model (Apache 2.0, ~421M parameters, CPU-capable). The watch context plus the candidates become
  the *state*, and a `choice` question over the candidate commands (+ `none`) returns a label with a
  calibrated probability in one encoder pass. Laya's distribution is multiplied with the decoder's.
  `pip install laya`, then `--system1 laya`; `scripts/check_laya.py` prints the raw answer format of
  your installed version.

**Thresholds.** `≥ 0.80` execute; `0.55–0.80` ask (haptic double pulse + "yes? fist to confirm");
below that, consult System 2 if enabled, else reject. Commands flagged `always_confirm`
(`emergency`) never auto-execute. Confirmation is the confirm gesture (`fist`), cancel is `pinch`,
and any other gesture supersedes the pending request.

**System 2** (`ClaudeSystem2`, optional) is consulted only for low-confidence input. It receives
the vocabulary cheat-sheet, context, recent history and candidates, and must return structured JSON
(`command | none`, confidence, one-line rationale) via the Anthropic SDK with a JSON schema output
format. Its answer can only ever produce a *confirm request*, never a direct execution. Default
model `claude-opus-5-5` at low effort, with server-side refusal fallbacks enabled; set
`EngineConfig.system2_model` to change it. Needs `pip install anthropic` and `ANTHROPIC_API_KEY`.

## Vocabulary

`think2watch/vocab/default.json` (copy it and pass `--vocab my.json` to change):

| input | command | ferrum action |
|---|---|---|
| fist · flex · extend · pinch · double (then pause) | select · next · prev · back · home | `ui.*` |
| fist flex / fist extend / fist double | yes / no / ok | `text.reply` |
| pinch flex / pinch extend | later / busy | `text.reply` |
| flex flex / flex extend / flex double | time / timer / music | `app.open`, `timer.start`, `media.play_pause` |
| extend flex / extend extend / extend double | call / text / help | `call.start`, `app.open`, `display.show` |
| double flex / double extend / double double | mute / dismiss / **emergency** (always confirm) | `audio.mute`, `notification.dismiss`, `sos.trigger` |

`priors` in the same file encode context: which commands are more likely on which watch screen.

## The Ferrum seam

Everything that leaves the engine is a `FerrumCommand` (`ferrum.command.v1`):

```json
{"action":"text.reply","args":{"text":"Yes"},"confidence":0.93,"via":"system1","command":"yes",
 "ts_ms":2550.0,"id":"087511cd080c","source":"think2watch","schema":"ferrum.command.v1"}
```

`FerrumBridge.send(cmd) -> FerrumAck` is the only contract. Shipped transports: `mock`, `stdout`,
`serial:PORT[:BAUD]` (one JSON line per command to a watch MCU, optional `ok`/`err` ack line) and
`http://...` (POST JSON). A Ferrum integration, or whatever ferret already uses to talk to a
microcontroller, is one more subclass of about twenty lines; `HttpBridge` is the template. The
action names are listed in `think2watch/ferrum/schema.py`; a watch firmware implements a subset and
acks unknown actions with `ok=false`.

Note: no public project called "Ferrum" matching an AI-to-microcontroller layer turned up in a web
search while building this, and the `ferret` repository was not reachable from this session, so
the bridge is written against a generic contract rather than a specific Ferrum API.

## Data format

`data/raw/<label>/NNN.csv` per burst (DC-removed counts) and `session_*_raw.csv` per session, with
`t_ms,ch0[,ch1...]` columns and a `# fs=1000 ...` meta line. The same shape your lab guide used,
extended to N channels; see `data/README.md`.

## Scaling path

1. **More MyoWare channels** (the UNO Q has 6 analog inputs): set `N_CH` in the sketch and
   `--channels N`; features become `7·N + 4`, nothing else changes. The Bridge link tops out around
   4 channels at 1 kHz; lower `FS` for ENV-only channels.
2. **Separate the vocabulary from the sensor count.** With more gestures the codebook grows
   combinatorially; `max_sequence_len` and the beam width are config.
3. **Sequence models for text.** Replace `GestureClassifier` behind the same `predict_proba`
   interface with a 1-D conv/TDS encoder trained with CTC over a gesture alphabet, as in Meta's
   open [emg2qwerty](https://github.com/facebookresearch/emg2qwerty) dataset (108 users, 346 h,
   two 16-channel bands) and the *Nature* 2025 generic neuromotor interface. That is the step that
   turns gesture-words into typing, and it needs a multi-channel band, not one MyoWare.
4. **Personalisation.** Even Meta's generic decoders gained 16 % from per-user fine-tuning; the
   record/train loop here is already per-user.

## Repo map

```
think2watch/config.py        SignalConfig / EngineConfig / Config (JSON-serialisable)
think2watch/emg/             sources (sim, csv, serial, bridge), windowing (detector), features, io, collect
think2watch/model/           GestureClassifier (sklearn), dataset loader
think2watch/engine/          Vocabulary, SequenceDecoder, DecisionEngine, System1 (argmax, laya), System2 (claude)
think2watch/ferrum/          FerrumCommand schema + transports
think2watch/pipeline.py      source → detector → classifier → engine → bridge
think2watch/demo.py          simulated end-to-end run with scoring
think2watch/cli/             record, train, live, demo
firmware/serial_emg/         generic Arduino streamer (binary frames over USB serial)
firmware/uno_q_app/          UNO Q App Lab sketch + python/main.py + install notes
scripts/check_laya.py        verifies the Laya integration against the real model
tests/                       32 tests, all synthetic
```

## Status and gaps

* Verified here: the full pipeline on synthetic data, the frame protocol, the engine logic, the
  Ferrum transports (HTTP against a local server), the CLIs end to end, the Claude System-2 call
  shape against a fake client, the Laya fusion against a fake agent.
* Not verified here: Laya against real weights (Hugging Face was unreachable from the build
  container; run `scripts/check_laya.py`), the UNO Q sketch on a board, and any real sEMG.
  The sketch follows the official Bridge API reference; compile it in App Lab before trusting it.
* `config.adc_bits` only affects the simulator's mid-rail; the detector works on counts relative
  to the measured resting level, so 10-, 12- and 14-bit boards all work unchanged.
