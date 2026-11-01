# WRAITH Neuromotor — Build & Test Roadmap (every route)

The empowering truth first: **the model is basically handed to you.** Meta released
the code, the pretrained generic weights, and a 100-person dataset, all open for
non-commercial use. The hard part they did, training a cross-user model on thousands
of people, you do not have to repeat. Your job as a solo maker is three things: get
matching sEMG signals, personalize and deploy the model, and wire it into the watch.
And the models are tiny, 4.4 to 6.5 million parameters, so your Mac can run and even
retrain them. Here is every route.

## Route 0 — Test it on your Mac this week, zero hardware

- The repo is already cloned at `scratchpad/neuromotor-repo`.
- Create the conda env, run `download_models` for the pretrained checkpoints and the
  100-participant dataset, and open the eval notebooks: `discrete_gestures_eval`,
  `handwriting_eval`, `wrist_eval`.
- You will watch the generic models decode real sEMG into gestures, typed text, and
  wrist angle. This proves the entire software pipeline before you spend a cent.
- Apple Silicon runs the inference fine over PyTorch MPS or CPU, because the models
  are only a few million parameters.
- **Cost $0. Time: an afternoon.** This is where to start.

## Route 1 — Get real sEMG on your own arm (cheap to serious)

Ways to see your own muscle signals, cheapest first.

| Option | Channels | ~Cost | Why |
|---|---|---|---|
| BioAmp EXG Pill / MyoWare 2.0 | 1 | $20–40 | Learn electrode placement, see your EMG on a scope |
| Used Myo armband (Thalmic) | 8 | $100–300 | A real wearable sEMG ring plus IMU over BLE, on your arm today |
| OpenBCI Ganglion / Cyton | 4 / 8 | $200–500 | Research-grade signal quality, streams to Python |
| DIY neurband build | 8 | $50–150 | Open ADS1298 + nRF52832 band, closest to Meta's design |

The **used Myo armband** is the sweet spot for learning: it is an eight-channel sEMG
ring you can wear and stream into Python right now.

Caveat: eight channels is not the sixteen the released weights expect. These are
perfect for learning, visualizing, and training your own smaller models, but to run
Meta's pretrained generic models directly you need a sixteen-channel band.

## Route 2 — Build the WRAITH 16-channel band (to match the models)

- Sixteen bipolar channels, two TI ADS1299 at 24 bits, 2 kHz, 20 mm within-pair
  spacing, sixteen gold sprung electrodes in a ring around the strap, 40 Hz
  high-pass. The code assumes a circular array, so lay the electrodes out that way.
- Start from the neurband open design, scale from eight to sixteen channels, and
  bring it into the ESP32-S3 over SPI.
- This is the only build that runs Meta's pretrained generic models as-is.

## Route 3 — Make the AI model: what actually goes into it

The real ingredients of an ML model are **data, compute, architecture, a training
loop, evaluation, and deployment.** Two of those, the architecture and the training
loop, are already written for you. So is a lot of the data. Here is the lifecycle and
the solo shortcut.

1. **Data is the moat.** Meta's advantage was thousands of recorded participants. You
   get a 100-person head start for free.
2. **Collect your own** by building a prompter: show a gesture, a phrase, or a target
   angle, record synchronized sEMG plus the label, and align for reaction time. This
   is exactly the "prompted data collection" the paper describes.
3. **The shortcut: personalize, do not train generic from scratch.** Training a
   generic model needs a crowd. Fine-tuning the released generic model on about
   twenty minutes of *your* data gave Meta up to thirty percent more bandwidth. A
   solo maker starts from their weights and personalizes, which is light enough to do
   on your Mac.
4. **Train your own gestures.** Define a custom vocabulary beyond Meta's nine. Your
   own macros: a pinch to launch a tool, a twist to scroll.
5. **Compute.** Inference and personalization run on your Mac over MPS. Anything
   larger or from scratch goes on a rented cloud GPU, for example RunPod, Lambda, or
   Vast, at roughly thirty cents to two dollars an hour on spot instances.
6. **Evaluate** with the metrics in the code: closed-loop error for gestures,
   character error and words-per-minute for handwriting, angle error for wrist.
7. **Optimize for the watch.** Distill to a small model, hidden size around 128 with
   one or two LSTM layers, then quantize to int8. That runs on the ESP32-S3 for
   always-on gestures. The full 6.5M model is too heavy for real-time on the S3, so
   keep it on the phone and run the distilled one on-wrist.

## Route 4 — Where inference lives (deployment map)

- **Phone or PC:** runs all three models easily through ONNX or CoreML. The
  handwriting conformer belongs here.
- **ESP32-S3 on the wrist:** a distilled gesture model for always-available,
  screen-free wake gestures.
- **The band streams raw sixteen-channel sEMG over BLE** to the phone for heavy
  decoding, but only when handwriting or wrist control is active. Streaming raw sEMG
  is why Meta's band gets about four hours, so stream on demand, not always.
- Remember the released code is offline. The architectures are causal and
  streaming-capable, so building the real-time loop is on you, but it is designed to
  be buildable.

## Route 5 — The dream: what this unlocks on WRAITH

- **Air-handwriting into LoRa mesh text.** Write in the air, send off-grid messages
  with no keyboard and no network. This is the killer fusion of the two halves of
  WRAITH, the neuromotor input and the mesh radio.
- **Gesture macros.** Pinches and taps launch apps, trigger the RF tools, and drive
  the UI, eyes-free and screen-free.
- **Wrist-angle cursor** to scroll the skeleton watch face and aim menus.
- **Sensor fusion.** Combine sEMG with the BMI270 motion data and the ToF depth
  sensor for richer pose and gesture.
- **Adaptive personalization.** The watch quietly fine-tunes to you over weeks, a
  watch that learns your hands.
- **Silent, covert control** for the field-tool persona.

## Reality and licensing

- CC-BY-NC-4.0 means a personal and research build is fine. You cannot sell a product
  that uses their weights or data. If you ever productize, you train your own model on
  your own collected data.
- This is a Phase 2 track. Ship the core watch first; the band and the model are a
  parallel effort you can begin on your Mac today.

## Fastest path to "it works"

1. This week: Route 0 on your Mac, watch it decode.
2. Then: a used Myo, real signals on your arm, streamed into Python.
3. Collect twenty to thirty minutes of your gestures and personalize a small model.
4. Build the sixteen-channel band, stream to the phone, run distilled gestures
   on-wrist.
5. Wire air-handwriting into LoRa mesh text. Dream realized.
