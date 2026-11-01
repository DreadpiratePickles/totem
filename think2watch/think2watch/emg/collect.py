"""Run a source through the detector and collect segments (used by record CLI, sim training, tests)."""
from __future__ import annotations

from typing import Callable

import numpy as np

from ..config import SignalConfig
from .sources import SampleSource
from .windowing import Segment, SegmentDetector


def collect_segments(
    source: SampleSource,
    cfg: SignalConfig,
    max_ms: float | None = None,
    max_segments: int | None = None,
    chunk_ms: int = 20,
    on_segment: Callable[[Segment], None] | None = None,
    detector: SegmentDetector | None = None,
) -> tuple[list[Segment], SegmentDetector]:
    det = detector or SegmentDetector(cfg)
    chunk_n = cfg.ms_to_samples(chunk_ms)
    segments: list[Segment] = []
    while True:
        chunk = source.read(chunk_n)
        if chunk.shape[0] == 0:
            break
        for seg in det.feed(chunk):
            segments.append(seg)
            if on_segment:
                on_segment(seg)
        if max_segments is not None and len(segments) >= max_segments:
            break
        if max_ms is not None and det.t_ms >= max_ms:
            break
    return segments, det
