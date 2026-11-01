"""End-to-end demonstration on synthetic sEMG: train, run a scripted session, score it.

Everything here is simulated; it proves the plumbing and the decision logic, not that a person's
gestures are separable. Replace SimSource with a serial/bridge source and the same code runs live.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from difflib import SequenceMatcher

import numpy as np

from .config import Config, SignalConfig
from .emg.collect import collect_segments
from .emg.sim import SimSource, label_segments
from .engine.decision import Decision, DecisionEngine
from .engine.system1 import System1Backend
from .engine.vocabulary import Vocabulary
from .ferrum.bridge import FerrumBridge, MockBridge
from .model.dataset import features_for
from .model.gesture_clf import GestureClassifier, cross_validate
from .pipeline import Pipeline


@dataclass
class DemoReport:
    n_train: int
    cv_accuracy: float
    expected: list[str]
    got: list[str]
    accuracy: float
    extras: int
    decisions: list[Decision] = field(default_factory=list)
    bridge_actions: list[str] = field(default_factory=list)
    confirm_requests: int = 0
    segments: int = 0
    unmatched_segments: int = 0

    def summary(self) -> str:
        lines = [
            f"training bursts: {self.n_train}  (5-fold CV accuracy {self.cv_accuracy:.3f})",
            f"scripted commands: {len(self.expected)}  decoded correctly: {int(round(self.accuracy * len(self.expected)))}"
            f"  extras: {self.extras}  confirm requests: {self.confirm_requests}",
            f"command accuracy: {self.accuracy:.3f}",
        ]
        width = max([len(x) for x in self.expected + self.got] + [8])
        lines.append(f"{'expected':<{width}}  {'got':<{width}}")
        for e, g in zip(self.expected, self.got + [""] * (len(self.expected) - len(self.got))):
            mark = "" if e == g else "  <-- mismatch"
            lines.append(f"{e:<{width}}  {g:<{width}}{mark}")
        for g in self.got[len(self.expected):]:
            lines.append(f"{'':<{width}}  {g:<{width}}  <-- extra")
        return "\n".join(lines)


def simulate_training_set(cfg: SignalConfig, gestures: list[str], n_per_gesture: int = 40, seed: int = 0):
    """Run a random gesture script through the real detector; label segments by overlap."""
    rng = np.random.default_rng(seed)
    script = [g for g in gestures for _ in range(n_per_gesture)]
    rng.shuffle(script)
    src = SimSource(cfg, gestures=gestures, seed=seed, script=list(script), gap_ms=(800, 1400))
    segments, _ = collect_segments(src, cfg)
    labels = label_segments(segments, src.events)
    X = [features_for(s.data, s.fs, cfg) for s, l in zip(segments, labels) if l is not None]
    y = [l for l in labels if l is not None]
    return np.array(X), np.array(y), labels.count(None)


def build_test_script(vocab: Vocabulary, n_items: int, rng: np.random.Generator,
                      within_gap=(250, 600), between_gap=(1500, 2200)):
    """Random commands from the vocabulary -> (gesture, gap_ms) script and the expected command list."""
    items = [(seq, cmd) for seq, cmd in vocab.codebook.items()] + [((g,), c) for g, c in vocab.direct.items()]
    script: list[tuple[str, int]] = []
    expected: list[str] = []
    for _ in range(n_items):
        seq, cmd = items[int(rng.integers(len(items)))]
        for k, g in enumerate(seq):
            last = k == len(seq) - 1
            gap = int(rng.integers(*between_gap)) if last else int(rng.integers(*within_gap))
            script.append((g, gap))
        if vocab.always_confirm(cmd):
            # the user confirms a critical command with the confirm gesture
            script[-1] = (script[-1][0], int(rng.integers(*within_gap)))
            script.append((vocab.confirm_gesture, int(rng.integers(*between_gap))))
        expected.append(cmd)
    return script, expected


def score(expected: list[str], got: list[str]) -> tuple[float, int]:
    sm = SequenceMatcher(None, expected, got, autojunk=False)
    matched = sum(b.size for b in sm.get_matching_blocks())
    return (matched / len(expected) if expected else 1.0), len(got) - matched


def run_demo(
    cfg: Config | None = None,
    vocab: Vocabulary | None = None,
    n_train: int = 40,
    n_test: int = 30,
    seed: int = 0,
    system1: System1Backend | None = None,
    bridge: FerrumBridge | None = None,
    verbose: bool = False,
    kind: str = "logreg",
) -> DemoReport:
    cfg = cfg or Config()
    vocab = vocab or Vocabulary.default()
    bridge = bridge or MockBridge()

    X, y, unmatched = simulate_training_set(cfg.signal, vocab.gestures, n_train, seed)
    cv_acc, _, _ = cross_validate(X, y, kind=kind)
    clf = GestureClassifier(kind=kind).fit(X, y)

    rng = np.random.default_rng(seed + 1)
    script, expected = build_test_script(vocab, n_test, rng)
    src = SimSource(cfg.signal, gestures=vocab.gestures, seed=seed + 2, script=script)
    engine = DecisionEngine(vocab, cfg.engine, system1=system1)
    pipe = Pipeline(cfg, vocab, clf, engine, bridge, src, verbose=verbose)
    stats = pipe.run()

    got = [d.command for d in stats.decisions_list if d.path in ("execute", "confirmed")]
    acc, extras = score(expected, got)
    return DemoReport(
        n_train=int(len(y)), cv_accuracy=cv_acc, expected=expected, got=got, accuracy=acc, extras=extras,
        decisions=stats.decisions_list, bridge_actions=getattr(bridge, "actions", []),
        confirm_requests=sum(1 for d in stats.decisions_list if d.path == "confirm_request"),
        segments=stats.segments, unmatched_segments=unmatched,
    )
