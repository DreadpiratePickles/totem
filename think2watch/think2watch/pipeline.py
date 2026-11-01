"""Glue: source -> detector -> features -> classifier -> engine -> bridge, on the sample clock."""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Callable

from .config import Config
from .emg.features import segment_features
from .emg.sources import SampleSource
from .emg.windowing import SegmentDetector
from .engine.decision import Decision, DecisionEngine, GestureEvent
from .engine.vocabulary import Vocabulary
from .ferrum.bridge import FerrumBridge
from .ferrum.schema import FerrumCommand
from .model.gesture_clf import GestureClassifier


@dataclass
class PipelineStats:
    samples: int = 0
    segments: int = 0
    dropped_long: int = 0
    decisions: int = 0
    sent: int = 0
    acks_failed: int = 0
    seconds: float = 0.0
    events: list[GestureEvent] = field(default_factory=list)
    decisions_list: list[Decision] = field(default_factory=list)


class Pipeline:
    def __init__(
        self,
        cfg: Config,
        vocab: Vocabulary,
        clf: GestureClassifier,
        engine: DecisionEngine,
        bridge: FerrumBridge,
        source: SampleSource,
        chunk_ms: int = 20,
        verbose: bool = True,
        on_decision: Callable[[Decision], None] | None = None,
        detector: SegmentDetector | None = None,
    ):
        self.cfg = cfg
        self.vocab = vocab
        self.clf = clf
        self.engine = engine
        self.bridge = bridge
        self.source = source
        self.chunk_n = cfg.signal.ms_to_samples(chunk_ms)
        self.verbose = verbose
        self.on_decision = on_decision
        self.det = detector or SegmentDetector(cfg.signal)
        self.stats = PipelineStats()

    def _log(self, msg: str) -> None:
        if self.verbose:
            print(msg, flush=True)

    def _handle(self, decisions: list[Decision]) -> None:
        for d in decisions:
            self.stats.decisions += 1
            self.stats.decisions_list.append(d)
            if d.path in ("execute", "confirmed"):
                ack = self.bridge.send(FerrumCommand.from_decision(d, self.vocab))
                self.stats.sent += 1
                if not ack.ok:
                    self.stats.acks_failed += 1
                self._log(f"{d}  -> bridge {'ok' if ack.ok else 'FAILED'} {ack.detail}")
            elif d.path == "confirm_request":
                self.bridge.haptic("double")
                self.bridge.show(f"{d.command}? ({self.vocab.confirm_gesture} to confirm)")
                self._log(str(d))
            else:
                self._log(str(d))
            if self.on_decision:
                self.on_decision(d)

    def step(self) -> bool:
        """Process one chunk. Returns False at end of stream."""
        chunk = self.source.read(self.chunk_n)
        if chunk.shape[0] == 0:
            return False
        self.stats.samples += chunk.shape[0]
        sc = self.cfg.signal
        for seg in self.det.feed(chunk):
            self.stats.segments += 1
            feats = segment_features(seg.data, seg.fs, sc.zc_threshold, sc.wamp_threshold, sc.envelope_ms)
            probs = self.clf.predict_proba(feats)
            ev = GestureEvent(t_ms=seg.end_ms, probs=probs, duration_ms=seg.duration_ms)
            self.stats.events.append(ev)
            self._log(f"[{ev.t_ms / 1000:7.2f}s] gesture {ev.top:<8} p={probs[ev.top]:.2f} dur={seg.duration_ms:.0f}ms")
            self._handle(self.engine.on_gesture(ev))
        self._handle(self.engine.tick(self.det.t_ms, busy=self.det.busy))
        return True

    def run(self, max_ms: float | None = None) -> PipelineStats:
        if self.verbose and not self.det.calibrated:
            self._log(f"calibrating resting level for {self.cfg.signal.calibration_ms} ms, keep still...")
        announced = False
        while self.step():
            if not announced and self.det.calibrated:
                announced = True
                self._log(f"calibrated: resting rms={self.det.resting_rms:.1f} counts, onset={self.det.onset_level:.1f}")
            if max_ms is not None and self.det.t_ms >= max_ms:
                break
        # End of stream: let any open sequence or pending confirmation time out.
        far = self.det.t_ms + max(self.cfg.engine.sequence_timeout_ms, self.cfg.engine.confirm_timeout_ms) + 1
        self._handle(self.engine.tick(far, busy=False))
        self.stats.dropped_long = self.det.dropped_long
        self.stats.seconds = self.det.t_ms / 1000.0
        return self.stats
