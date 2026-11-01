# sEMG Neuromotor Interface — Understanding and Application to WRAITH

Source: Meta/CTRL-labs "A generic non-invasive neuromotor interface for human-computer
interaction" (Nature 2025; open preprint bioRxiv 2024.02.23.581779), and the code
release `facebookresearch/generic-neuromotor-interface`. Facts below are from the
preprint full text unless marked otherwise.

## What it is

Surface electromyography read at the wrist, decoded by neural networks into computer
input. Three tasks are demonstrated, all **streaming / real-time** and, critically,
**generic across users with no per-person calibration**:
- **Discrete gestures** (taps, swipes, pinches).
- **Handwriting** (write with a finger, get text).
- **Wrist angle** (continuous 1D control, e.g. a cursor).

The headline is "generic": models trained on a large population work out of the box
on a new user. Personalizing adds up to ~30% more input bandwidth but is optional.

## Hardware (the sEMG-RD research device)

| Spec | Value |
|---|---|
| Electrodes | 48 gold-plated brass, 6.5 mm diameter, sprung (pogo-style) |
| Channels | 16 bipolar, oriented proximo-distal along the forearm |
| Pair spacing | 20 mm center-to-center within each bipolar pair |
| Circumferential spacing | 10.6–15 mm (four band sizes for different wrists) |
| Mechanical | 16 pods in a kinematic chain with flexible joints; remainder electrodes are shield/ground |
| Sampling | 2 kHz per channel |
| Analog front end | low-noise; 20 Hz hardware high-pass |
| Link / power | streams over Bluetooth; **battery life > 4 hours** |

The band is a conformable electrode array, not a rigid puck. The watch body holds
the digital capsule (battery, Bluetooth, microcontroller, ADC); the sensing lives
around the wrist.

## Models

All three are streaming architectures. Preprocessing starts with a 40 Hz high-pass.

| Task | Architecture | Size | Output | Closed-loop performance (naive users, no calibration) |
|---|---|---|---|---|
| Discrete gestures | downsample 2 kHz→200 Hz → LayerNorm → 1D conv → 3 LSTM layers → classifier | up to 60.2M params (trained on 6,527 participants); scales down | gesture events | ~0.5 target acquisitions/sec; ~7% offline error |
| Handwriting | custom cross-spectral-density features → rotational-invariance module (FC + LeakyReLU, averaged over ±1 channel rotations) → 15-layer streaming **conformer** (4 heads, conv kernel 8) → CTC-style char decode | tunable 1M–60M params | text characters | 17.0 adjusted words/min; character error ~0.04 |
| Wrist angle | streaming model on the same preprocessed sEMG | — | continuous angle / cursor | reasonable 1D cursor control |

Released checkpoint sizes, confirmed from the code: discrete gestures **6.48M
params**, wrist **4.40M params**; handwriting is a small 15-layer conformer (count
not asserted in the repo). The 60.2M figures above come from the paper's scaling
study, not the released weights.

Two facts matter for us:
- **The models are streaming and generic.** No calibration dance per user.
- **Rotation invariance is built in.** The handwriting model averages over channel
  rotations, so the band does not have to be worn in a perfectly fixed orientation.

## What is released, and the license

- Training + evaluation code, **pretrained checkpoints**, and a dataset of **100
  participants per task** (the paper itself trained on far more, up to 6,527).
- **License: CC-BY-NC-4.0 — non-commercial.** Fine for a personal build. A blocker
  for anything sold. (Preprint text is CC-BY-NC-ND.)

## How we apply it to WRAITH

This is a second major subsystem. Treat it as **Phase 2**, designed in now, built
after the core watch works.

### The band becomes the sensor
To reuse the pretrained generic models directly, match Meta's sensing geometry:
- **16 bipolar channels** from gold-plated sprung contacts, proximo-distal, **20 mm
  within-pair spacing**, distributed around the strap in pod-like segments with flex
  joints. Deviate from this and the released weights stop transferring, forcing a
  retrain on your own collected data.
- An 8-channel first pass is a valid reduced build for bring-up, but it will not run
  the released 16-channel checkpoints as-is.

### Front end and acquisition
- **Biopotential AFE:** 16 channels, high-resolution, 2 kHz, with the 20 Hz hardware
  high-pass. Two TI ADS1299 (8-ch, 24-bit) or an ADS1298 pair. These sit in the
  watch body or a strap pod and talk to the ESP32-S3 over SPI.
- Firmware applies the 40 Hz high-pass and buffers the 16×2 kHz stream.

### Where inference runs
- **Discrete gestures:** a small model on the downsampled 200 Hz stream is plausibly
  within the ESP32-S3's budget, giving always-available on-wrist gestures. The 60.2M
  model is for max accuracy; a much smaller one on the scaling curve trades accuracy
  for fit.
- **Handwriting and wrist:** the 15-layer conformer is too heavy for the ESP32-S3.
  Stream the channels over BLE to a phone or PC running the released models. They are
  real-time there.
- Streaming raw sEMG is why Meta's band gets only ~4 hours. On-device gesture
  inference (no streaming) is the power-smart default; stream only when handwriting
  or wrist control is active.

### Reference design to start from
The open-source **neurband** project (8-channel ADS1298 + nRF52832, dry gold
electrodes on a flex, 3D-printed band, with KiCad, FreeCAD, and Zephyr files) is a
ready template for the electrode band and AFE. Start there, then scale to 16
channels and integrate with the ESP32-S3. (Source: the public `jlcjak/neurband`
repo found during research; verify its contents before relying on it.)

### De-risk order
1. On a PC, reproduce the repo's evaluation with the released checkpoints and the
   100-participant dataset. Confirm the pipeline before touching hardware.
2. Build the band and AFE; capture raw 16-channel sEMG; confirm signal quality.
3. Feed captured data through the released models offline.
4. Bring up BLE streaming → phone decode for handwriting/wrist.
5. Distill and quantize a small gesture model for on-device.

## Confirmed from the released code

- **16 channels, 2 kHz** (`constants.py`: `EMG_NUM_CHANNELS=16`, `EMG_SAMPLE_RATE=2000`). The code treats the array as a **circular ring** (rotation augmentation is a circular roll over channels), consistent with 16 electrodes worn around the wrist.
- **Discrete gestures:** `Conv1d(16->512, k=21, s=10)` -> ReLU -> LayerNorm -> **3x LSTM(512)** -> `Linear(512->9)`. **6,482,953 params.** Output is 9 gesture types at **200 Hz**. Reinhard dynamic-range compression as preprocessing. 8 s training window.
- **Wrist:** MPF spectral features -> rotation-invariant MLP(512) -> **2x LSTM(512)** -> `Linear(512->1)`. **4,400,129 params.** Output **50 Hz**, 1-D flex/extension. 4 s window.
- **Handwriting:** MPF features -> rotation-invariant MLP -> **15-layer causal Conformer** (ffn 128, 4 heads, kernel 8) -> CTC greedy decode, vocab 100. Param count not asserted in the repo (released config is small).
- **Streaming:** the released code runs **batch / offline** eval. The architectures are causal and streaming-capable (causal windowed attention, left-context bookkeeping), but no real-time runtime loop is shipped. We build the streaming loop.
- **Compute:** training is multi-GPU (8x G4/G5-class nodes); eval runs on one device and CPU is supported. Because the models are only ~4-6.5M params, **inference runs on a laptop**, and checkpoints are tens of MB at fp32, a few MB at int8.
- **On-device feasibility:** the full 6.5M gesture model (3x LSTM-512 at 200 Hz, roughly 1.3 GMAC/s) is about 3-12x too heavy for real-time on the ESP32-S3. A **distilled** model (hidden ~128, 1-2 layers) + int8 is feasible on-device; the phone runs all three easily.
- **License:** code + data CC-BY-NC-4.0; no separate weights license stated.

Local clone kept at `scratchpad/neuromotor-repo` (nothing was installed or executed).

See `neuromotor-build-roadmap.md` for how to test and build it.
