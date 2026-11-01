"""Hand-crafted time-domain sEMG features.

The seven per-channel features are the classic Hudgins/Phinyomark set (MAV, RMS, WL, ZC, SSC,
WAMP, VAR). Count features and WL are normalised by window length so bursts of different duration
are comparable. `segment_features` appends four whole-burst shape features (duration, peak/mean
ratio, time-to-peak fraction, pulse count), which is what separates a double tap from a long press.
Feature vector layout: [mav_ch0..chN, rms_ch0..chN, ..., var_ch0..chN, dur_s, peak_ratio, t_peak_frac, n_pulses].
"""
from __future__ import annotations

import numpy as np

from .windowing import moving_rms

FEATURE_NAMES = ("mav", "rms", "wl", "zc", "ssc", "wamp", "var")
SEGMENT_EXTRA = ("dur_s", "peak_ratio", "t_peak_frac", "n_pulses")


def _as2d(x) -> np.ndarray:
    x = np.asarray(x, dtype=float)
    return x[:, None] if x.ndim == 1 else x


def window_features(x, zc_threshold: float = 2.0, wamp_threshold: float = 6.0) -> np.ndarray:
    """7 features per channel on a DC-removed window x [n, ch] -> [7*ch]."""
    x = _as2d(x)
    x = x - x.mean(axis=0, keepdims=True)
    n = x.shape[0]
    if n < 3:
        raise ValueError("need at least 3 samples")
    d = np.diff(x, axis=0)
    mav = np.abs(x).mean(axis=0)
    rms = np.sqrt((x * x).mean(axis=0))
    wl = np.abs(d).sum(axis=0) / n
    zc = ((x[:-1] * x[1:] < 0) & (np.abs(x[:-1] - x[1:]) >= zc_threshold)).sum(axis=0) / n
    ssc = ((d[:-1] * d[1:] < 0) & ((np.abs(d[:-1]) >= zc_threshold) | (np.abs(d[1:]) >= zc_threshold))).sum(axis=0) / n
    wamp = (np.abs(d) >= wamp_threshold).sum(axis=0) / n
    var = x.var(axis=0)
    return np.concatenate([mav, rms, wl, zc, ssc, wamp, var])


def count_pulses(env: np.ndarray, threshold: float, min_gap: int) -> int:
    """Number of envelope excursions above `threshold`, merging gaps shorter than min_gap samples."""
    above = env > threshold
    if not above.any():
        return 0
    edges = np.diff(above.astype(int))
    starts = list(np.where(edges == 1)[0] + 1)
    ends = list(np.where(edges == -1)[0] + 1)
    if above[0]:
        starts.insert(0, 0)
    if above[-1]:
        ends.append(len(env))
    count = 1
    for k in range(1, len(starts)):
        if starts[k] - ends[k - 1] >= min_gap:
            count += 1
    return count


def segment_features(
    data,
    fs: int,
    zc_threshold: float = 2.0,
    wamp_threshold: float = 6.0,
    envelope_ms: int = 50,
    pulse_gap_ms: int = 40,
) -> np.ndarray:
    """window_features over the whole burst + [dur_s, peak_ratio, t_peak_frac, n_pulses]."""
    x = _as2d(data)
    x = x - x.mean(axis=0, keepdims=True)
    base = window_features(x, zc_threshold, wamp_threshold)
    env_n = max(1, int(round(envelope_ms * fs / 1000)))
    env = moving_rms(x, env_n).max(axis=1)
    n = x.shape[0]
    peak = float(env.max())
    mean = float(env.mean()) + 1e-9
    dur_s = n / fs
    peak_ratio = peak / mean
    t_peak_frac = float(np.argmax(env)) / n
    n_pulses = count_pulses(env, 0.5 * peak, max(1, int(round(pulse_gap_ms * fs / 1000))))
    return np.concatenate([base, [dur_s, peak_ratio, t_peak_frac, float(n_pulses)]])


def feature_names(n_channels: int, segment: bool = True) -> list[str]:
    names = [f"{f}_ch{c}" for f in FEATURE_NAMES for c in range(n_channels)]
    if segment:
        names += list(SEGMENT_EXTRA)
    return names
