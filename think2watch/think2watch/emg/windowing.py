"""Windowing, envelope and streaming burst (segment) detection for sEMG."""
from __future__ import annotations

from dataclasses import dataclass

import numpy as np

from ..config import SignalConfig


def sliding_windows(x: np.ndarray, win: int, hop: int) -> np.ndarray:
    """Split x [n, ch] into overlapping windows -> [n_win, win, ch]."""
    x = np.asarray(x)
    if x.ndim == 1:
        x = x[:, None]
    n = x.shape[0]
    if n < win:
        return np.empty((0, win, x.shape[1]), dtype=x.dtype)
    starts = np.arange(0, n - win + 1, hop)
    return np.stack([x[s : s + win] for s in starts])


def moving_rms(x: np.ndarray, n: int) -> np.ndarray:
    """Causal moving RMS per channel over the last n samples; same shape as x [n, ch]."""
    x = np.asarray(x, dtype=float)
    if x.ndim == 1:
        x = x[:, None]
    sq = x * x
    c = np.vstack([np.zeros((1, sq.shape[1])), np.cumsum(sq, axis=0)])
    idx = np.arange(1, sq.shape[0] + 1)
    lo = np.maximum(0, idx - n)
    return np.sqrt((c[idx] - c[lo]) / (idx - lo)[:, None])


@dataclass
class Segment:
    """One detected muscle burst. `data` is DC-removed ADC counts, shape [n, ch]."""

    start_sample: int
    end_sample: int
    fs: int
    data: np.ndarray

    @property
    def duration_ms(self) -> float:
        return 1000.0 * self.data.shape[0] / self.fs

    @property
    def start_ms(self) -> float:
        return 1000.0 * self.start_sample / self.fs

    @property
    def end_ms(self) -> float:
        return 1000.0 * self.end_sample / self.fs


class SegmentDetector:
    """Streaming burst detector: hysteresis on a moving-RMS envelope, plus a merge gap.

    The first `calibration_ms` of data are treated as rest and give the DC level and resting RMS.
    A segment opens when the envelope exceeds onset_k * resting_rms and closes when it drops
    below offset_k * resting_rms for longer than merge_gap_ms (so a double tap is one segment).
    Contractions longer than max_segment_ms are dropped (a held fist is not a gesture).
    """

    IDLE, ACTIVE, HOLD = "idle", "active", "hold"

    def __init__(self, cfg: SignalConfig):
        self.cfg = cfg
        self.fs = cfg.sample_rate_hz
        self.env_n = cfg.ms_to_samples(cfg.envelope_ms)
        self.calib_n = cfg.ms_to_samples(cfg.calibration_ms)
        self.min_n = cfg.ms_to_samples(cfg.min_segment_ms)
        self.max_n = cfg.ms_to_samples(cfg.max_segment_ms)
        self.merge_n = cfg.ms_to_samples(cfg.merge_gap_ms)
        self.n_seen = 0
        self.dc: np.ndarray | None = None
        self.resting_rms: float | None = None
        self._calib: list[np.ndarray] = []
        self._tail = np.zeros((0, cfg.n_channels))
        self._hist = np.zeros((0, cfg.n_channels))
        self._state = self.IDLE
        self._wait_release = False
        self._seg_start = 0
        self._seg_end = 0
        self._hold_since = 0
        self.dropped_long = 0
        self.n_segments = 0

    # -- calibration --------------------------------------------------------------------------
    def set_baseline(self, dc, resting_rms: float) -> None:
        self.dc = np.asarray(dc, dtype=float)
        self.resting_rms = max(float(resting_rms), 1e-6)

    @property
    def calibrated(self) -> bool:
        return self.resting_rms is not None

    @property
    def onset_level(self) -> float:
        return max(self.cfg.onset_k * self.resting_rms, self.cfg.min_onset_counts)

    @property
    def offset_level(self) -> float:
        return max(self.cfg.offset_k * self.resting_rms, 0.5 * self.cfg.min_onset_counts)

    @property
    def t_ms(self) -> float:
        return 1000.0 * self.n_seen / self.fs

    @property
    def busy(self) -> bool:
        """True while a burst is open or in its merge window (the engine holds its timers then)."""
        return self._state != self.IDLE

    # -- streaming ----------------------------------------------------------------------------
    def feed(self, chunk) -> list[Segment]:
        chunk = np.asarray(chunk, dtype=float)
        if chunk.ndim == 1:
            chunk = chunk[:, None]
        out: list[Segment] = []
        if chunk.shape[0] == 0:
            return out

        if not self.calibrated:
            self._calib.append(chunk)
            self.n_seen += chunk.shape[0]
            if self.n_seen >= self.calib_n:
                calib = np.vstack(self._calib)
                dc = calib.mean(axis=0)
                self.set_baseline(dc, float(np.sqrt(((calib - dc) ** 2).mean())))
                self._calib = []
            return out

        x = chunk - self.dc
        if self._state == self.IDLE:  # slow DC tracking while idle (electrode drift)
            alpha = min(1.0, chunk.shape[0] / (2.0 * self.fs))
            self.dc = (1 - alpha) * self.dc + alpha * chunk.mean(axis=0)

        ext = np.vstack([self._tail, x])
        env = moving_rms(ext, self.env_n)[self._tail.shape[0] :].max(axis=1)
        base = self.n_seen
        self._hist = np.vstack([self._hist, x])
        hist_start = base + x.shape[0] - self._hist.shape[0]
        on, off = self.onset_level, self.offset_level

        for i in range(x.shape[0]):
            a = base + i
            e = env[i]
            if self._wait_release:
                if e < off:
                    self._wait_release = False
                continue
            if self._state == self.IDLE:
                if e > on:
                    self._state = self.ACTIVE
                    self._seg_start = max(a - self.env_n, hist_start)
            elif self._state == self.ACTIVE:
                if a + 1 - self._seg_start >= self.max_n:
                    self._state = self.IDLE
                    self._wait_release = True
                    self.dropped_long += 1
                elif e < off:
                    self._state = self.HOLD
                    self._seg_end = a + 1
                    self._hold_since = a
            else:  # HOLD
                if e > on:
                    self._state = self.ACTIVE
                elif a - self._hold_since >= self.merge_n:
                    self._state = self.IDLE
                    data = self._hist[self._seg_start - hist_start : self._seg_end - hist_start].copy()
                    if data.shape[0] >= self.min_n:
                        self.n_segments += 1
                        out.append(Segment(self._seg_start, self._seg_end, self.fs, data))

        self.n_seen += x.shape[0]
        self._tail = ext[-(self.env_n - 1) :] if self.env_n > 1 else np.zeros((0, x.shape[1]))
        if self._state == self.IDLE:
            keep = self.max_n + 2 * self.env_n
            if self._hist.shape[0] > keep:
                self._hist = self._hist[-keep:]
        else:
            self._hist = self._hist[max(0, self._seg_start - hist_start) :]
        return out
