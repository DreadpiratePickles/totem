# Learning sEMG: this notebook → your own research → the watch

A primer that takes you from the eval notebook in front of you to running your own
experiments with real sensors, and then to building the watch.

## Part 1 — What this notebook does (run it, then read it)

1. Dismiss the "Jupyter news?" popup with **No**.
2. Menu **Run → Run All Cells**.

What each part does:
- **Imports + config:** sets `TASK_NAME="discrete_gestures"`, data to `~/emg_data`,
  models to `~/emg_models`.
- **Download cell:** pulls the 3-user `small_subset` dataset and the pretrained
  gesture model. One to two minutes the first time.
- **Existence checks:** errors out clearly if the download did not land.
- **Load model:** reads `model_config.yaml` and the `.ckpt` checkpoint onto CPU.
- **Build dataset:** `make_dataset` turns one held-out recording into model input.
- **Inference:** the model emits, for every timestep at 200 Hz, a probability for
  each of the 9 gesture types.
- **Evaluate + plot:** `compute_cler` gives the closed-loop error rate, and the plot
  overlays the predicted gesture-probability traces on the true gesture event times.

**What success looks like:** probability spikes that line up with the real gesture
markers, and a low error rate. That is the whole pipeline, raw muscle signal to
decoded intent, running on your Mac.

Then: open `explore_data.ipynb` to see the raw 16-channel signal, and run the
`handwriting-eval` and `wrist-eval` notebooks too.

## Part 2 — The mental model (how any of this works)

Every task here is the same five-stage pipeline: **Signal → Labels → Features →
Model → Metric.**

- **Signal.** sEMG is tiny muscle voltages, microvolts, read by electrodes on the
  skin. The device uses 16 bipolar channels around the wrist, sampled at 2 kHz and
  high-passed at 40 Hz to remove drift. Each finger motion recruits different
  muscles, so each gesture is a distinct spatiotemporal pattern across the 16
  channels.
- **Labels (ground truth).** To train or score a model you must know what the person
  did and when. Gestures carry a name and a time, handwriting carries the prompt
  text, wrist carries the measured angle. No labels, no learning.
- **Features.** Gestures use Reinhard dynamic-range compression. Handwriting and
  wrist use MPF features: the signal power across frequency bands per channel. This
  turns raw voltage into something a small network can learn from.
- **Model.** Maps the channel stream to the output. These are small, 4 to 6.5 million
  parameters, and generic, meaning they work on a new person with no calibration.
- **Metric.** Closed-loop error rate for gestures, character error and words-per-
  minute for handwriting, angle error for wrist. Offline means scored on recordings;
  closed-loop means driving something live, which is harder.

The levers you control as a researcher: the **sensor**, the **data you collect**,
the **gestures you define**, and the **model you train**. Meta handed you the
architecture, the training code, and a starter dataset. That is most of the work,
already done.

## Part 3 — Doing your own research with sensors

The loop is: hypothesis → collect data → train → evaluate → iterate.

1. **Get a sensor** (start cheap): a used Myo armband (8 channels), OpenBCI, or a
   BioAmp board. See `neuromotor-build-roadmap.md`, Route 1.
2. **Electrode placement is everything.** Bipolar pairs around the forearm near the
   wrist, aligned along the muscle. Good skin contact is the difference between clean
   signal and garbage. This is the single biggest determiner of results.
3. **Capture synchronized data.** Stream EMG with timestamps and log labels at the
   same time. Build a tiny prompter that shows "pinch now" and records the moment.
   Watch for reaction-time offset between the cue and the actual movement.
4. **Look before you train.** Use `explore_data.ipynb` as a template, plot your own
   channels, and confirm you can see the gesture by eye before asking a model to.
5. **Start tiny.** Two or three gestures, a few minutes each, a small classifier.
   Prove the loop end to end before scaling up.
6. **Reuse vs. train your own.** Eight-channel hobby gear cannot run the released
   16-channel weights. Train your own small model on your own data. If you later
   build a 16-channel band with matching geometry, you can personalize Meta's generic
   model instead, for a ~30% gain.
7. **Evaluate honestly.** Hold out data you never trained on, report the error, then
   test it live. Closed-loop always feels harder than the offline number suggests.
8. **Iterate** on placement, channel count, window length, and model size.

Pitfalls to expect: data quality dominates everything; label alignment is subtle;
a model can overfit one recording session; and electrodes shift between wears, so a
model trained one day can degrade the next. The paper's rotation-invariance tricks
exist precisely to fight that.

## Part 4 — From research to the watch

The watch is this same pipeline, productized into a wearable:
- 16 bipolar gold electrodes built into the **strap**, in a ring, 20 mm pair spacing.
- A biopotential front end (two ADS1299) digitizing 16 channels at 2 kHz.
- The ESP32-S3 acquiring over SPI, running a small distilled gesture model on-wrist,
  and streaming raw channels over BLE to a phone for the heavier handwriting and
  wrist models.

Your laptop research directly writes the watch's spec: which gestures, how big a
model fits on-device, the electrode layout, the real on-wrist accuracy. Nothing you
learn now is throwaway.

Phases: this notebook (now) → real signals on your arm → collect and personalize →
build the band → integrate into the watch → air-handwriting into LoRa mesh text.

## Do this today
1. Run this notebook; read every cell; study the plot.
2. Open `explore_data.ipynb` and look at raw sEMG.
3. Run the handwriting and wrist eval notebooks.
4. Order a sensor. A used Myo is the fastest route to your own signals.
