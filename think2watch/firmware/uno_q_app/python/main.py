"""think2watch - Arduino UNO Q Linux side (App Lab python/main.py).

Receives EMG frames pushed by sketch/sketch.ino over the Bridge, runs the think2watch pipeline
(burst detection -> features -> gesture classifier -> decision engine) and forwards commands to the
watch through a Ferrum bridge. Everything heavy runs here on the Cortex-A53s; the MCU only samples.

Setup on the board (see ../README.md): put the think2watch wheel in ../python-libraries/, the
trained model in ../data/gesture.joblib, then Run the App in App Lab.
"""
from __future__ import annotations

import os
import time
from pathlib import Path

from arduino.app_utils import App, Bridge

from think2watch.config import Config
from think2watch.emg.bridge_source import BridgeSource
from think2watch.engine.decision import DecisionEngine
from think2watch.engine.factory import make_system1, make_system2
from think2watch.engine.system1 import Context
from think2watch.engine.vocabulary import Vocabulary
from think2watch.ferrum.bridge import make_bridge
from think2watch.model.gesture_clf import GestureClassifier
from think2watch.pipeline import Pipeline

APP_DIR = Path(__file__).resolve().parent.parent
MODEL = os.environ.get("T2W_MODEL", str(APP_DIR / "data" / "gesture.joblib"))
WATCH_BRIDGE = os.environ.get("T2W_BRIDGE", "stdout")          # e.g. http://watch.local:8080/cmd or serial:/dev/ttyUSB0
SYSTEM1 = os.environ.get("T2W_SYSTEM1", "argmax")               # argmax | laya
SYSTEM2 = os.environ.get("T2W_SYSTEM2", "0") == "1"             # Claude fallback for ambiguous input

cfg = Config()
cfg.signal.adc_bits = 14                                        # UNO Q MCU ADC
cfg.signal.n_channels = int(os.environ.get("T2W_CHANNELS", "1"))
cfg.engine.system1_backend = SYSTEM1
cfg.engine.use_system2 = SYSTEM2

vocab = Vocabulary.default()
clf = GestureClassifier.load(MODEL)
engine = DecisionEngine(
    vocab, cfg.engine,
    system1=make_system1(cfg.engine.system1_backend, vocab, cfg.engine),
    system2=make_system2(cfg.engine.use_system2, cfg.engine, vocab),
    context=Context(screen="home"),
)
watch = make_bridge(WATCH_BRIDGE)
source = BridgeSource(cfg.signal, bridge=Bridge)                # registers "emg_frame" and asks the MCU to stream
pipe = Pipeline(cfg, vocab, clf, engine, watch, source, verbose=True)
print(f"think2watch: model={MODEL} bridge={WATCH_BRIDGE} system1={SYSTEM1} system2={SYSTEM2}")


def loop() -> None:
    # One pipeline step per call; step() returns False only when no frames arrived within the read timeout.
    if not pipe.step():
        print(f"no frames from the MCU (dropped={source.dropped_frames}, bad={source.bad_frames}); is the sketch running?")
        time.sleep(0.5)


App.run(user_loop=loop)
