"""Synthetic sEMG generator.

This exists so the whole pipeline (detector -> features -> classifier -> engine -> bridge) can be
exercised and tested without hardware. The gesture signatures below are invented: a burst is
band-limited Gaussian noise under an amplitude envelope, with per-gesture amplitude, duration,
frequency band and pulse count. Do NOT read accuracy on simulated data as accuracy on a person.
"""
from __future__ import annotations

import time
from dataclasses import dataclass

import numpy as np

from ..config import SignalConfig
from .sources import SampleSource


@dataclass(frozen=True)
class Signature:
    amp_uv: float
    dur_ms: tuple[int, int]
    band: tuple[float, float]
    pulses: int = 1
    rise: float = 0.2


GESTURE_SIGNATURES: dict[str, Signature] = {
    "fist": Signature(amp_uv=450, dur_ms=(400, 650), band=(30, 350), pulses=1, rise=0.15),
    "flex": Signature(amp_uv=220, dur_ms=(300, 500), band=(40, 250), pulses=1, rise=0.30),
    "extend": Signature(amp_uv=160, dur_ms=(200, 350), band=(80, 400), pulses=1, rise=0.20),
    "pinch": Signature(amp_uv=90, dur_ms=(120, 220), band=(60, 300), pulses=1, rise=0.20),
    "double": Signature(amp_uv=260, dur_ms=(450, 650), band=(40, 300), pulses=2, rise=0.15),
}


@dataclass
class SimEvent:
    gesture: str
    start_ms: float
    end_ms: float


def bandlimited_noise(n: int, fs: int, lo: float, hi: float, rng: np.random.Generator) -> np.ndarray:
    white = rng.standard_normal(n)
    spec = np.fft.rfft(white)
    f = np.fft.rfftfreq(n, 1.0 / fs)
    spec[(f < lo) | (f > hi)] = 0
    x = np.fft.irfft(spec, n)
    return x / (x.std() + 1e-12)


def burst_envelope(n: int, pulses: int, rise: float) -> np.ndarray:
    if pulses <= 1:
        env = np.ones(n)
        r = max(1, min(n // 2, int(rise * n)))
        env[:r] = np.linspace(0, 1, r) ** 2
        env[n - r :] = np.linspace(1, 0, r) ** 2
        return env
    env = np.zeros(n)
    gap = int(0.15 * n)
    seg = max(1, (n - gap * (pulses - 1)) // pulses)
    for k in range(pulses):
        s = k * (seg + gap)
        env[s : s + seg] = np.sin(np.pi * np.linspace(0, 1, seg))
    return env


def synth_burst(sig: Signature, fs: int, rng: np.random.Generator) -> np.ndarray:
    """One burst in microvolts, shape [n]."""
    dur = int(rng.integers(sig.dur_ms[0], sig.dur_ms[1] + 1))
    n = max(8, int(dur * fs / 1000))
    carrier = bandlimited_noise(n, fs, sig.band[0], sig.band[1], rng)
    return sig.amp_uv * rng.uniform(0.75, 1.25) * burst_envelope(n, sig.pulses, sig.rise) * carrier


class SimSource(SampleSource):
    """Streams rest noise with gesture bursts; records ground truth in `events`.

    script: optional list of gesture names or (gesture, gap_ms_after) tuples. With a script the
    stream ends after the last item (+tail). Without one it runs forever with random gestures.
    """

    def __init__(
        self,
        cfg: SignalConfig,
        gestures: list[str] | None = None,
        seed: int = 0,
        gap_ms: tuple[int, int] = (700, 1500),
        noise_uv: float = 5.0,
        uv_per_count: float = 0.8,
        script: list | None = None,
        realtime: bool = False,
        lead_in_ms: int = 1500,
        tail_ms: int = 1500,
    ):
        self.cfg = cfg
        self.fs = cfg.sample_rate_hz
        self.n_channels = cfg.n_channels
        self.rng = np.random.default_rng(seed)
        self.gestures = list(gestures) if gestures else list(GESTURE_SIGNATURES)
        unknown = set(self.gestures) - set(GESTURE_SIGNATURES)
        if unknown:
            raise ValueError(f"no simulated signature for gestures {sorted(unknown)}")
        self.script = None if script is None else [(g, None) if isinstance(g, str) else (g[0], g[1]) for g in script]
        self._pos = 0
        self._done = False
        self.realtime = realtime
        self.gap_ms = gap_ms
        self.noise_uv = noise_uv
        self.uv_per_count = uv_per_count
        self.tail_ms = tail_ms
        self.mid = 2 ** (cfg.adc_bits - 1)
        self.full = 2**cfg.adc_bits - 1
        self.channel_gain: dict[str, np.ndarray] = {}
        for g in self.gestures:
            gain = self.rng.uniform(0.3, 1.0, self.n_channels)
            gain[self.rng.integers(self.n_channels)] = 1.0
            self.channel_gain[g] = gain
        self.events: list[SimEvent] = []
        self._chunks: list[np.ndarray] = []
        self._queued = 0
        self._t_queued = 0
        self._enqueue_rest(lead_in_ms)

    # -- generation ------------------------------------------------------------------------------
    def _noise(self, n: int) -> np.ndarray:
        return self.noise_uv * self.rng.standard_normal((n, self.n_channels))

    def _enqueue_uv(self, uv: np.ndarray) -> None:
        counts = np.clip(np.round(uv / self.uv_per_count + self.mid), 0, self.full)
        self._chunks.append(counts)
        self._queued += counts.shape[0]
        self._t_queued += counts.shape[0]

    def _enqueue_rest(self, ms: float) -> None:
        n = int(round(ms * self.fs / 1000))
        if n > 0:
            self._enqueue_uv(self._noise(n))

    def _enqueue_next(self) -> None:
        if self.script is not None:
            if self._pos >= len(self.script):
                self._enqueue_rest(self.tail_ms)
                self._done = True
                return
            g, gap = self.script[self._pos]
            self._pos += 1
            if gap is None:
                gap = int(self.rng.integers(self.gap_ms[0], self.gap_ms[1]))
        else:
            g = self.gestures[int(self.rng.integers(len(self.gestures)))]
            gap = int(self.rng.integers(self.gap_ms[0], self.gap_ms[1]))
        burst = synth_burst(GESTURE_SIGNATURES[g], self.fs, self.rng)
        uv = burst[:, None] * self.channel_gain[g][None, :] + self._noise(burst.shape[0])
        start_ms = self._t_queued / self.fs * 1000.0
        self.events.append(SimEvent(g, start_ms, start_ms + burst.shape[0] / self.fs * 1000.0))
        self._enqueue_uv(uv)
        self._enqueue_rest(gap)

    # -- SampleSource -----------------------------------------------------------------------------
    def read(self, n: int) -> np.ndarray:
        while self._queued < n and not self._done:
            self._enqueue_next()
        if self._queued == 0:
            return np.empty((0, self.n_channels))
        buf = np.vstack(self._chunks)
        out, rest = buf[:n], buf[n:]
        self._chunks = [rest] if rest.shape[0] else []
        self._queued = rest.shape[0]
        if self.realtime:
            time.sleep(out.shape[0] / self.fs)
        return out


def label_segments(segments, events: list[SimEvent], tolerance_ms: float = 120.0) -> list[str | None]:
    """Match detected segments to ground-truth events by overlap; None when nothing overlaps."""
    labels: list[str | None] = []
    for seg in segments:
        best, best_ov = None, 0.0
        for ev in events:
            ov = min(seg.end_ms, ev.end_ms + tolerance_ms) - max(seg.start_ms, ev.start_ms - tolerance_ms)
            if ov > best_ov:
                best, best_ov = ev, ov
        labels.append(best.gesture if best is not None and best_ov > 0 else None)
    return labels
