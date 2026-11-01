"""Vocabulary: gestures -> commands, directly or through a codebook of gesture sequences."""
from __future__ import annotations

import json
from importlib import resources
from pathlib import Path


class Vocabulary:
    def __init__(self, d: dict):
        self.name: str = d.get("name", "unnamed")
        self.description: str = d.get("description", "")
        self.gestures: list[str] = list(d["gestures"])
        self.commands: dict[str, dict] = dict(d["commands"])
        self.direct: dict[str, str] = dict(d.get("direct", {}))
        self.codebook: dict[tuple[str, ...], str] = {tuple(k.split()): v for k, v in d.get("codebook", {}).items()}
        self.priors: dict[str, dict[str, float]] = dict(d.get("priors", {}))
        self.confirm_gesture: str = d["confirm_gesture"]
        self.cancel_gesture: str = d["cancel_gesture"]
        self._validate()
        self._prefixes: set[tuple[str, ...]] = set()
        for seq in self.codebook:
            for k in range(1, len(seq)):
                self._prefixes.add(seq[:k])

    def _validate(self) -> None:
        gset = set(self.gestures)
        for g in (self.confirm_gesture, self.cancel_gesture):
            if g not in gset:
                raise ValueError(f"confirm/cancel gesture {g!r} is not in gestures")
        for g, cmd in self.direct.items():
            if g not in gset or cmd not in self.commands:
                raise ValueError(f"direct mapping {g!r} -> {cmd!r} references an unknown gesture or command")
        for seq, cmd in self.codebook.items():
            if any(g not in gset for g in seq) or cmd not in self.commands:
                raise ValueError(f"codebook entry {' '.join(seq)!r} -> {cmd!r} references an unknown gesture or command")
        for name, c in self.commands.items():
            if "ferrum" not in c or "action" not in c["ferrum"]:
                raise ValueError(f"command {name!r} has no ferrum.action")

    # -- loading ------------------------------------------------------------------------------
    @classmethod
    def from_file(cls, path: str | Path) -> "Vocabulary":
        return cls(json.loads(Path(path).read_text()))

    @classmethod
    def default(cls) -> "Vocabulary":
        return cls(json.loads(resources.files("think2watch.vocab").joinpath("default.json").read_text()))

    @classmethod
    def resolve(cls, spec: str | Path = "default") -> "Vocabulary":
        if str(spec) == "default":
            return cls.default()
        return cls.from_file(spec)

    # -- lookups ------------------------------------------------------------------------------
    def lookup(self, seq: tuple[str, ...]) -> str | None:
        """Command for a complete gesture sequence (codebook first, then single-gesture direct map)."""
        seq = tuple(seq)
        if seq in self.codebook:
            return self.codebook[seq]
        if len(seq) == 1:
            return self.direct.get(seq[0])
        return None

    def has_longer(self, seq: tuple[str, ...]) -> bool:
        """True when some codebook entry extends `seq` (so the decoder should wait for more)."""
        return tuple(seq) in self._prefixes

    def is_valid_prefix(self, seq: tuple[str, ...]) -> bool:
        seq = tuple(seq)
        return seq in self._prefixes or self.lookup(seq) is not None

    def prior(self, screen: str, command: str) -> float:
        return float(self.priors.get(f"screen:{screen}", {}).get(command, 1.0))

    def ferrum_action(self, command: str) -> dict:
        fa = self.commands[command]["ferrum"]
        return {"action": fa["action"], "args": dict(fa.get("args", {}))}

    def always_confirm(self, command: str) -> bool:
        return bool(self.commands[command].get("always_confirm", False))

    def sequences_for(self, command: str) -> list[tuple[str, ...]]:
        out = [seq for seq, c in self.codebook.items() if c == command]
        out += [(g,) for g, c in self.direct.items() if c == command]
        return out

    def describe(self) -> str:
        """Human/LLM-readable cheat sheet of the whole vocabulary."""
        lines = [f"Vocabulary '{self.name}': {self.description}", "Gestures: " + ", ".join(self.gestures)]
        lines.append("Single gesture (then pause):")
        for g, c in self.direct.items():
            lines.append(f"  {g:>8} -> {c}: {self.commands[c].get('desc', '')}")
        lines.append("Sequences:")
        for seq, c in self.codebook.items():
            lines.append(f"  {' '.join(seq):>16} -> {c}: {self.commands[c].get('desc', '')}")
        lines.append(f"Confirm = {self.confirm_gesture}, cancel = {self.cancel_gesture}")
        return "\n".join(lines)
