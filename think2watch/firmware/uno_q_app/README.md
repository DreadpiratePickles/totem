# think2watch on the Arduino UNO Q (App Lab)

The MCU (STM32U585) samples the MyoWare and pushes frames over the Bridge; the Linux side
(Qualcomm QRB2210, Debian) runs the whole think2watch pipeline in `python/main.py`.

## Install on the board

App Lab manages `app.yaml` and `sketch/sketch.yaml` itself, so this folder ships only the files
you own. Create the App in App Lab and import these files into it:

1. **Build the think2watch wheel** on your computer, from the repo root:

   ```bash
   pip wheel --no-deps -w firmware/uno_q_app/python-libraries .
   ```

2. **Train a model** (`python -m think2watch.cli.train ...`) and copy `models/gesture.joblib`
   to `firmware/uno_q_app/data/gesture.joblib`. Record the training data with the serial
   firmware on a USB Arduino, or record on the UNO Q itself by swapping `--source bridge` into
   `think2watch.cli.record` inside an App (same pipeline).

3. In **App Lab > Apps > Create new App**, name it `think2watch`, then use **Import file / Import folder**
   to add `sketch/sketch.ino`, `python/main.py`, `python/requirements.txt`, the
   `python-libraries/` folder and the `data/` folder. (Apps live in `/home/arduino/ArduinoApps/<name>/`
   on the board; copying the folder there over SSH works too.)

4. Wire the sensor: MyoWare 2.0 **ENV -> A0**, **+ -> 3V3**, **- -> GND**. Powering the sensor from
   3.3 V keeps its output inside the MCU's 3.3 V / 14-bit ADC range.

5. **Run**. The Serial Monitor tab shows `think2watch emg streamer ready`; the Python tab shows
   calibration, detected gestures and decisions. Commands go to `T2W_BRIDGE` (default `stdout`).

## Environment knobs (python/main.py)

| variable | default | meaning |
|---|---|---|
| `T2W_MODEL` | `data/gesture.joblib` | trained classifier |
| `T2W_BRIDGE` | `stdout` | watch transport: `stdout`, `http://host/cmd`, `serial:/dev/ttyUSB0:115200` |
| `T2W_CHANNELS` | `1` | must match `N_CH` in the sketch |
| `T2W_SYSTEM1` | `argmax` | `laya` to use the Laya decision model (add `laya` to requirements.txt) |
| `T2W_SYSTEM2` | `0` | `1` enables the Claude fallback (needs `anthropic` + `ANTHROPIC_API_KEY`) |

## Link budget

Bridge facts from the official API reference: `Serial1 <-> /dev/ttyHS1` at 115200 bps, at most
256 bytes per message from the sketch, oversize notifications dropped. The sketch sends
`64 / N_CH` samples per frame (137 bytes for one channel, about 16 frames/s, ~2.2 kB/s).
Four channels at 1 kHz is the practical ceiling of this link; beyond that lower `FS`
(the MyoWare ENV output only needs a few hundred Hz).
