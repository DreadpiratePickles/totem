"""Sample sources: anything that yields [n, channels] arrays of ADC counts.

Specs accepted by `open_source()`:
    sim[:seed=N][:gestures=a,b,c]     synthetic sEMG (see sim.py) - plumbing tests only
    csv:<file-or-dir>                 replay recorded CSV (t_ms,ch0,...)
    serial:<port>[:baud]              Arduino running firmware/serial_emg (binary frame protocol)
    bridge                            Arduino UNO Q App Lab Bridge (see bridge_source.py)
"""
from __future__ import annotations

import struct
import time
from abc import ABC, abstractmethod
from pathlib import Path

import numpy as np

from ..config import SignalConfig
from .io import load_csv_samples


class SampleSource(ABC):
    fs: int
    n_channels: int

    @abstractmethod
    def read(self, n: int) -> np.ndarray:
        """Return up to n samples as float array [n, channels]. An empty array means end of stream."""

    def close(self) -> None:
        pass

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()


class CsvSource(SampleSource):
    """Replays one CSV file or every CSV in a directory (sorted), optionally in real time."""

    def __init__(self, path: str | Path, fs: int, realtime: bool = False):
        p = Path(path)
        files = sorted(p.glob("*.csv")) if p.is_dir() else [p]
        if not files:
            raise FileNotFoundError(f"no CSV files under {p}")
        arrays, metas = zip(*(load_csv_samples(f) for f in files))
        self._data = np.vstack(arrays)
        self.fs = int(metas[0].get("fs", fs))
        self.n_channels = self._data.shape[1]
        self._pos = 0
        self._realtime = realtime

    def read(self, n: int) -> np.ndarray:
        if self._pos >= self._data.shape[0]:
            return np.empty((0, self.n_channels))
        out = self._data[self._pos : self._pos + n].astype(float)
        self._pos += out.shape[0]
        if self._realtime:
            time.sleep(out.shape[0] / self.fs)
        return out


FRAME_MAGIC = b"EM"
FRAME_HEADER = struct.Struct("<2sBBI")  # magic, n_channels, n_samples, sequence number


def encode_frame(samples: np.ndarray, seq: int) -> bytes:
    """Host-side encoder (used by tests and by the UNO Q bridge shim). samples: [nsamp, nch] uint16."""
    s = np.ascontiguousarray(np.asarray(samples, dtype="<u2"))
    payload = s.tobytes()
    chk = int(np.bitwise_xor.reduce(np.frombuffer(payload, dtype=np.uint8))) if payload else 0
    return FRAME_HEADER.pack(FRAME_MAGIC, s.shape[1], s.shape[0], seq & 0xFFFFFFFF) + payload + bytes([chk])


class FrameParser:
    """Incremental parser for the binary frame protocol shared with firmware/serial_emg."""

    def __init__(self):
        self._buf = bytearray()
        self.frames: list[tuple[int, np.ndarray]] = []
        self.bad_frames = 0
        self.dropped_frames = 0
        self._last_seq: int | None = None

    def feed(self, data: bytes) -> list[np.ndarray]:
        self._buf += data
        out: list[np.ndarray] = []
        while True:
            i = self._buf.find(FRAME_MAGIC)
            if i < 0:
                if len(self._buf) > 1:
                    del self._buf[:-1]
                return out
            if i > 0:
                del self._buf[:i]
            if len(self._buf) < FRAME_HEADER.size:
                return out
            _, nch, nsamp, seq = FRAME_HEADER.unpack_from(self._buf, 0)
            if nch == 0 or nsamp == 0 or nch > 16 or nsamp > 128:
                self.bad_frames += 1
                del self._buf[:2]
                continue
            n_payload = nch * nsamp * 2
            total = FRAME_HEADER.size + n_payload + 1
            if len(self._buf) < total:
                return out
            payload = bytes(self._buf[FRAME_HEADER.size : FRAME_HEADER.size + n_payload])
            chk = self._buf[FRAME_HEADER.size + n_payload]
            if int(np.bitwise_xor.reduce(np.frombuffer(payload, dtype=np.uint8))) != chk:
                self.bad_frames += 1
                del self._buf[:2]
                continue
            del self._buf[:total]
            if self._last_seq is not None and seq != (self._last_seq + 1) & 0xFFFFFFFF:
                self.dropped_frames += 1
            self._last_seq = seq
            out.append(np.frombuffer(payload, dtype="<u2").astype(float).reshape(nsamp, nch))


class SerialSource(SampleSource):
    """Reads binary frames from an Arduino running firmware/serial_emg/serial_emg.ino."""

    def __init__(self, port: str, baud: int = 500000, n_channels: int = 1, fs: int = 1000, timeout: float = 0.05):
        import serial  # pyserial, imported lazily so the rest of the package has no hard dependency

        self._ser = serial.Serial(port, baud, timeout=timeout)
        self.fs = fs
        self.n_channels = n_channels
        self._parser = FrameParser()
        self._pending: list[np.ndarray] = []
        self._queued = 0
        time.sleep(0.3)
        self._ser.reset_input_buffer()
        self._ser.write(b"B")  # binary mode

    @property
    def dropped_frames(self) -> int:
        return self._parser.dropped_frames

    @property
    def bad_frames(self) -> int:
        return self._parser.bad_frames

    def read(self, n: int) -> np.ndarray:
        deadline = time.monotonic() + max(2.0, 4.0 * n / self.fs)
        while self._queued < n and time.monotonic() < deadline:
            data = self._ser.read(max(1, self._ser.in_waiting or 64))
            if data:
                for arr in self._parser.feed(data):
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
        self._ser.close()


def _parse_opts(parts: list[str]) -> dict:
    opts: dict = {}
    for p in parts:
        if not p:
            continue
        k, _, v = p.partition("=")
        if k == "gestures":
            opts[k] = [g for g in v.split(",") if g]
        elif k in ("seed",):
            opts[k] = int(v)
        else:
            opts[k] = v
    return opts


def open_source(spec: str, cfg: SignalConfig, realtime: bool = False) -> SampleSource:
    kind, _, rest = spec.partition(":")
    if kind == "sim":
        from .sim import SimSource

        return SimSource(cfg, realtime=realtime, **_parse_opts(rest.split(":")))
    if kind == "csv":
        return CsvSource(rest, cfg.sample_rate_hz, realtime=realtime)
    if kind == "serial":
        port, _, baud = rest.partition(":")
        return SerialSource(port or "/dev/ttyACM0", int(baud or 500000), cfg.n_channels, cfg.sample_rate_hz)
    if kind == "bridge":
        from .bridge_source import BridgeSource

        return BridgeSource(cfg)
    raise ValueError(f"unknown source spec: {spec!r}")
