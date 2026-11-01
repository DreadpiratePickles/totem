"""System 2: the slow, deliberate path, consulted only when System 1 is unsure.

System 2 never executes anything. It proposes a command (or none) with a confidence and a
rationale; the engine then routes that through the same confirm thresholds, so the worst case is
an extra haptic "did you mean X?" rather than an unwanted action.
"""
from __future__ import annotations

from abc import ABC, abstractmethod
from dataclasses import dataclass

from .system1 import Candidate, Context


@dataclass
class System2Result:
    command: str | None
    confidence: float
    rationale: str


class System2(ABC):
    name = "abstract"

    @abstractmethod
    def resolve(self, ctx: Context, candidates: list[Candidate], system1_rationale: str) -> System2Result:
        ...


class NullSystem2(System2):
    name = "null"

    def resolve(self, ctx, candidates, system1_rationale) -> System2Result:
        return System2Result(None, 0.0, "system2 disabled")
