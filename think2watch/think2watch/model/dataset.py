"""Load recorded gesture segments (data/raw/<label>/NNN.csv) into a feature matrix."""
from __future__ import annotations

from pathlib import Path

import numpy as np

from ..config import SignalConfig
from ..emg.features import segment_features
from ..emg.io import load_csv_samples


def features_for(data: np.ndarray, fs: int, cfg: SignalConfig) -> np.ndarray:
    return segment_features(data, fs, cfg.zc_threshold, cfg.wamp_threshold, cfg.envelope_ms)


def load_dataset(root: str | Path, cfg: SignalConfig) -> tuple[np.ndarray, np.ndarray, list[Path]]:
    """Each sub-directory of root is a label; each CSV inside is one burst. '*_raw.csv' files are skipped."""
    root = Path(root)
    X: list[np.ndarray] = []
    y: list[str] = []
    files: list[Path] = []
    for label_dir in sorted(p for p in root.iterdir() if p.is_dir()):
        for f in sorted(label_dir.glob("*.csv")):
            if f.name.endswith("_raw.csv"):
                continue
            data, meta = load_csv_samples(f)
            fs = int(meta.get("fs", cfg.sample_rate_hz))
            X.append(features_for(data, fs, cfg))
            y.append(label_dir.name)
            files.append(f)
    if not X:
        raise FileNotFoundError(f"no gesture CSVs under {root} (expected {root}/<label>/*.csv)")
    return np.array(X), np.array(y), files
