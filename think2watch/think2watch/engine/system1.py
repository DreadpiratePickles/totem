"""System 1: the fast, reflexive decision over a handful of candidate commands.

A System1Backend receives the decoder's candidates (command, probability from the gesture
classifier + sequence decoding) and the current context, and returns one command with a
calibrated confidence. ArgmaxBackend is the dependency-free default; LayaBackend (laya_backend.py)
uses the Laya decision model's `choice` primitive for the same job.
"""
from __future__ import annotations

from abc import ABC, abstractmethod
from collections import deque
from dataclasses import dataclass, field

from .vocabulary import Vocabulary


@dataclass
class Candidate:
    command: str
    prob: float
    sequence: tuple[str, ...] = ()


@dataclass
class Context:
    """What the watch and the recent past tell us; mutated by the host app and by the engine."""

    screen: str = "home"                                   # home | notification | call | timer | music | ...
    recent: deque = field(default_factory=lambda: deque(maxlen=8))   # (t_ms, command)
    notes: dict = field(default_factory=dict)              # free-form, e.g. {"notification": "Sam: dinner tonight?"}

    def describe(self) -> str:
        recent = ", ".join(c for _, c in list(self.recent)[-5:]) or "none"
        notes = "; ".join(f"{k}: {v}" for k, v in self.notes.items())
        s = f"Watch screen: {self.screen}. Recent commands: {recent}."
        return f"{s} {notes}" if notes else s


class System1Backend(ABC):
    name = "abstract"

    @abstractmethod
    def decide(self, ctx: Context, candidates: list[Candidate]) -> tuple[str, float, str]:
        """Return (command, confidence in [0, 1], rationale)."""


class ArgmaxBackend(System1Backend):
    """Decoder probability x context prior, renormalised. Confidence is scaled by the total
    candidate mass so an unknown or badly classified sequence lowers confidence instead of hiding."""

    name = "argmax"

    def __init__(self, vocab: Vocabulary):
        self.vocab = vocab

    def decide(self, ctx: Context, candidates: list[Candidate]) -> tuple[str, float, str]:
        if not candidates:
            raise ValueError("no candidates")
        scores = {c.command: c.prob * self.vocab.prior(ctx.screen, c.command) for c in candidates}
        z = sum(scores.values()) or 1.0
        best = max(scores, key=scores.get)
        mass = min(1.0, sum(c.prob for c in candidates))
        conf = scores[best] / z * mass
        ranked = ", ".join(f"{k}={v / z:.2f}" for k, v in sorted(scores.items(), key=lambda kv: -kv[1]))
        return best, conf, f"argmax[{ctx.screen}] {ranked}; mass={mass:.2f}"
