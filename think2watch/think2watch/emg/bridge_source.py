"""Arduino UNO Q source: frames pushed by the MCU sketch over the App Lab Bridge.

The sketch in firmware/uno_q_app samples the ADC and calls
    Bridge.notify("emg_frame", <bytes>)
with exactly the binary frame layout of firmware/serial_emg (so FrameParser is shared). On the
Linux side this class registers a handler with `Bridge.provide("emg_frame", ...)`; the handler
runs on the Bridge's own thread and drops frames into a queue that `read()` drains.

Facts from the official Bridge API reference (docs.arduino.cc, App Lab > Bridge > Bridge API):
  - transport is /dev/ttyHS1 <-> Serial1 at 115200 bps, routed by the arduino-router service
  - a message from the sketch may be at most 256 bytes; larger notifications are silently dropped
  - Python `bytes` <-> C++ `std::vector<uint8_t>`; provided handlers run one at a time on a thread
So at 1 kHz one channel is ~2.2 kB/s of payload against ~11 kB/s of link: fine. Four channels at
1 kHz is the practical ceiling; above that lower the sample rate (ENV output only needs ~200 Hz).
"""
from __future__ import annotations

import queue
import time

import numpy as np

from ..config import SignalConfig
from .sources import FrameParser, SampleSource

METHOD_FRAME = "emg_frame"
METHOD_START = "emg_start"
METHOD_STOP = "emg_stop"


class BridgeSource(SampleSource):
    def __init__(self, cfg: SignalConfig, bridge=None, start: bool = True, read_timeout: float = 2.0):
        if bridge is None:
            try:
                from arduino.app_utils import Bridge  # only exists on the UNO Q (App Lab runtime)
            except ImportError as e:  # pragma: no cover
                raise RuntimeError(
                    "arduino.app_utils is not available: run this inside an Arduino App Lab app on the UNO Q, "
                    "or use --source serial:/dev/ttyACM0 with firmware/serial_emg on a USB Arduino"
                ) from e
            bridge = Bridge
        self._bridge = bridge
        self.fs = cfg.sample_rate_hz
        self.n_channels = cfg.n_channels
        self._parser = FrameParser()
        self._q: queue.Queue[np.ndarray] = queue.Queue()
        self._pending: list[np.ndarray] = []
        self._queued = 0
        self._read_timeout = read_timeout
        self._bridge.provide(METHOD_FRAME, self._on_frame)
        if start:
            try:
                self._bridge.notify(METHOD_START, int(self.fs), int(self.n_channels))
            except Exception:
                pass  # older sketch without emg_start: it streams unconditionally

    # Runs on the Bridge thread. Keep it short; no Bridge.call() allowed here (would raise).
    def _on_frame(self, data) -> None:
        if isinstance(data, (list, tuple)):
            data = bytes(data)
        for arr in self._parser.feed(bytes(data)):
            self._q.put(arr)

    @property
    def dropped_frames(self) -> int:
        return self._parser.dropped_frames

    @property
    def bad_frames(self) -> int:
        return self._parser.bad_frames

    def read(self, n: int) -> np.ndarray:
        deadline = time.monotonic() + self._read_timeout
        while self._queued < n:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                break
            try:
                arr = self._q.get(timeout=remaining)
            except queue.Empty:
                break
            if arr.shape[1] != self.n_channels:
                self.n_channels = arr.shape[1]
            self._pending.append(arr)
            self._queued += arr.shape[0]
        if not self._pending:
            return np.empty((0, self.n_channels))
        buf = np.vstack(self._pending)
        out, rest = buf[:n], buf[n:]
        self._pending = [rest] if rest.shape[0] else []
        self._queued = rest.shape[0]
        return out

    def close(self) -> None:
        try:
            self._bridge.notify(METHOD_STOP)
        except Exception:
            pass
        try:
            self._bridge.unprovide(METHOD_FRAME)
        except Exception:
            pass
