"""Configuration dataclasses for the think2watch pipeline."""
from __future__ import annotations

import json
from dataclasses import asdict, dataclass, field
from pathlib import Path


@dataclass
class SignalConfig:
    sample_rate_hz: int = 1000
    n_channels: int = 1
    adc_bits: int = 12
    adc_vref_v: float = 3.3
    # Sliding-window parameters (continuous-classification path and offline analysis).
    window_ms: int = 200
    hop_ms: int = 50
    # Burst (segment) detection on the moving-RMS envelope. onset/offset are multiples of the
    # resting RMS measured during the calibration period at the start of a stream.
    envelope_ms: int = 50
    calibration_ms: int = 1000
    onset_k: float = 4.0
    offset_k: float = 2.0
    min_onset_counts: float = 4.0
    min_segment_ms: int = 80
    max_segment_ms: int = 1500
    merge_gap_ms: int = 150   # two bursts closer than this are one gesture (double tap)
    # Thresholds for the count-based features, in ADC counts after DC removal.
    zc_threshold: float = 2.0
    wamp_threshold: float = 6.0

    def ms_to_samples(self, ms: float) -> int:
        return max(1, int(round(ms * self.sample_rate_hz / 1000.0)))


@dataclass
class EngineConfig:
    sequence_timeout_ms: int = 900      # silence after a gesture that closes a sequence
    max_sequence_len: int = 3
    beam_width: int = 4
    exec_threshold: float = 0.80        # >= : execute immediately (System 1)
    confirm_threshold: float = 0.55     # >= : ask the user to confirm (haptic), else reject / System 2
    confirm_timeout_ms: int = 4000
    system1_backend: str = "argmax"     # "argmax" | "laya"
    laya_model: str = "convaiinnovations/laya"
    use_system2: bool = False
    system2_model: str = "claude-haiku-5-5"


@dataclass
class Config:
    signal: SignalConfig = field(default_factory=SignalConfig)
    engine: EngineConfig = field(default_factory=EngineConfig)
    vocab: str = "default"              # "default" (packaged) or a path to a vocabulary JSON

    def to_dict(self) -> dict:
        return asdict(self)

    @classmethod
    def from_dict(cls, d: dict) -> "Config":
        return cls(
            signal=SignalConfig(**d.get("signal", {})),
            engine=EngineConfig(**d.get("engine", {})),
            vocab=d.get("vocab", "default"),
        )

    def save(self, path: str | Path) -> None:
        Path(path).write_text(json.dumps(self.to_dict(), indent=2) + "\n")

    @classmethod
    def load(cls, path: str | Path) -> "Config":
        return cls.from_dict(json.loads(Path(path).read_text()))
