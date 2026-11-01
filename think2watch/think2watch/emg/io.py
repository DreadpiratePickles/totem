"""CSV read/write. Format: optional '# k=v k=v' meta line, header 't_ms,ch0,ch1,...', one row per sample."""
from __future__ import annotations

from pathlib import Path

import numpy as np


def _as2d(x) -> np.ndarray:
    x = np.asarray(x, dtype=float)
    return x[:, None] if x.ndim == 1 else x


def _coerce(v: str):
    for cast in (int, float):
        try:
            return cast(v)
        except ValueError:
            pass
    return v


def save_csv_samples(path: str | Path, data, fs: int, meta: dict | None = None) -> Path:
    data = _as2d(data)
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    meta = {"fs": fs, "n_channels": data.shape[1], **(meta or {})}
    t_ms = np.arange(data.shape[0]) / fs * 1000.0
    with open(path, "w") as f:
        f.write("# " + " ".join(f"{k}={v}" for k, v in meta.items()) + "\n")
        f.write("t_ms," + ",".join(f"ch{i}" for i in range(data.shape[1])) + "\n")
        np.savetxt(f, np.column_stack([t_ms, data]), delimiter=",", fmt="%.3f")
    return path


def load_csv_samples(path: str | Path) -> tuple[np.ndarray, dict]:
    """Return (data [n, ch], meta). Works with or without the '#' meta line."""
    meta: dict = {}
    with open(path) as f:
        first = f.readline()
        if first.startswith("#"):
            for kv in first[1:].split():
                k, _, v = kv.partition("=")
                meta[k] = _coerce(v)
            f.readline()  # header
        arr = np.loadtxt(f, delimiter=",", ndmin=2)
    return arr[:, 1:], meta
