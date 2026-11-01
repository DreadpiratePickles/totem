"""Sequence decoding and the execute / confirm / reject decision loop."""
from __future__ import annotations

import math
from dataclasses import dataclass, field

from ..config import EngineConfig
from .system1 import ArgmaxBackend, Candidate, Context, System1Backend
from .system2 import System2
from .vocabulary import Vocabulary


@dataclass
class GestureEvent:
    t_ms: float                      # end of the burst, on the sample clock
    probs: dict[str, float]          # classifier output over gesture classes
    duration_ms: float = 0.0

    @property
    def top(self) -> str:
        return max(self.probs, key=self.probs.get)


@dataclass
class Decision:
    t_ms: float
    path: str                        # execute | confirm_request | confirmed | rejected | ignored
    command: str | None
    confidence: float
    candidates: list[Candidate] = field(default_factory=list)
    rationale: str = ""
    via: str = "system1"             # system1 | system2 | user

    def __str__(self) -> str:
        cmd = self.command or "-"
        return f"[{self.t_ms / 1000:7.2f}s] {self.path:<15} {cmd:<10} conf={self.confidence:.2f} via={self.via}  {self.rationale}"


class SequenceDecoder:
    """Beam search over gesture sequences against the vocabulary, closed by a pause or by the
    codebook having no longer entry. Returns candidates (command, prob, sequence)."""

    def __init__(self, vocab: Vocabulary, cfg: EngineConfig):
        self.vocab = vocab
        self.cfg = cfg
        self.beams: list[tuple[tuple[str, ...], float]] = []
        self.last_t_ms: float | None = None

    @property
    def active(self) -> bool:
        return bool(self.beams)

    def push(self, ev: GestureEvent) -> list[Candidate] | None:
        items = sorted(ev.probs.items(), key=lambda kv: kv[1], reverse=True)[: self.cfg.beam_width]
        items = [(g, p) for g, p in items if p > 1e-6 and g in self.vocab.gestures]
        if not items:
            return None
        if not self.beams:
            beams = [((g,), math.log(p)) for g, p in items]
        else:
            beams = [(seq + (g,), lp + math.log(p)) for seq, lp in self.beams for g, p in items]
        beams.sort(key=lambda b: b[1], reverse=True)
        beams = beams[: self.cfg.beam_width * 2]
        valid = [b for b in beams if self.vocab.is_valid_prefix(b[0])]
        self.beams = valid or beams
        self.last_t_ms = ev.t_ms
        best_seq = self.beams[0][0]
        if len(best_seq) >= self.cfg.max_sequence_len or not self.vocab.has_longer(best_seq):
            return self.resolve()
        return None

    def tick(self, t_ms: float) -> list[Candidate] | None:
        if self.beams and self.last_t_ms is not None and t_ms - self.last_t_ms >= self.cfg.sequence_timeout_ms:
            return self.resolve()
        return None

    def resolve(self) -> list[Candidate]:
        total = sum(math.exp(lp) for _, lp in self.beams) or 1.0
        mass: dict[str, float] = {}
        best_seq: dict[str, tuple[tuple[str, ...], float]] = {}
        for seq, lp in self.beams:
            cmd = self.vocab.lookup(seq)
            if cmd is None:
                continue
            p = math.exp(lp) / total
            mass[cmd] = mass.get(cmd, 0.0) + p
            if cmd not in best_seq or p > best_seq[cmd][1]:
                best_seq[cmd] = (seq, p)
        self.beams = []
        self.last_t_ms = None
        cands = [Candidate(c, mass[c], best_seq[c][0]) for c in mass]
        cands.sort(key=lambda c: c.prob, reverse=True)
        return cands


class DecisionEngine:
    def __init__(
        self,
        vocab: Vocabulary,
        cfg: EngineConfig | None = None,
        system1: System1Backend | None = None,
        system2: System2 | None = None,
        context: Context | None = None,
    ):
        self.vocab = vocab
        self.cfg = cfg or EngineConfig()
        self.system1 = system1 or ArgmaxBackend(vocab)
        self.system2 = system2
        self.context = context or Context()
        self.decoder = SequenceDecoder(vocab, self.cfg)
        self._pending: tuple[Candidate, float, str] | None = None   # (candidate, t_ms, via)
        self.history: list[Decision] = []

    @property
    def pending(self) -> Candidate | None:
        return self._pending[0] if self._pending else None

    # -- inputs -------------------------------------------------------------------------------
    def on_gesture(self, ev: GestureEvent) -> list[Decision]:
        top = ev.top
        if top not in self.vocab.gestures:
            return self._emit(Decision(ev.t_ms, "ignored", None, ev.probs[top], rationale=f"'{top}' is not a command gesture"))
        out: list[Decision] = []
        if self._pending is not None:
            cand, _, via = self._pending
            self._pending = None
            if top == self.vocab.confirm_gesture:
                return self._execute(cand, ev.t_ms, "confirmed", f"confirmed with {top}", via="user")
            if top == self.vocab.cancel_gesture:
                return self._emit(Decision(ev.t_ms, "rejected", cand.command, cand.prob, [cand], "cancelled by user", via="user"))
            out += self._emit(Decision(ev.t_ms, "rejected", cand.command, cand.prob, [cand], "superseded by new input", via=via))
        cands = self.decoder.push(ev)
        if cands is None:
            return out
        return out + self._decide(cands, ev.t_ms)

    def tick(self, t_ms: float, busy: bool = False) -> list[Decision]:
        """Advance timers. `busy` means the muscle is currently active, so nothing times out yet:
        a sequence is only closed by silence, and a confirmation is not abandoned mid-gesture."""
        out: list[Decision] = []
        if busy:
            return out
        if self._pending is not None and t_ms - self._pending[1] >= self.cfg.confirm_timeout_ms:
            cand, _, via = self._pending
            self._pending = None
            out += self._emit(Decision(t_ms, "rejected", cand.command, cand.prob, [cand], "confirmation timed out", via=via))
        cands = self.decoder.tick(t_ms)
        if cands is not None:
            out += self._decide(cands, t_ms)
        return out

    # -- internals ----------------------------------------------------------------------------
    def _emit(self, d: Decision) -> list[Decision]:
        self.history.append(d)
        return [d]

    def _execute(self, cand: Candidate, t_ms: float, path: str, why: str, via: str) -> list[Decision]:
        self.context.recent.append((t_ms, cand.command))
        return self._emit(Decision(t_ms, path, cand.command, cand.prob, [cand], why, via=via))

    def _request_confirm(self, cand: Candidate, cands: list[Candidate], t_ms: float, why: str, via: str) -> list[Decision]:
        self._pending = (cand, t_ms, via)
        return self._emit(Decision(t_ms, "confirm_request", cand.command, cand.prob, cands, why, via=via))

    def _decide(self, cands: list[Candidate], t_ms: float) -> list[Decision]:
        if not cands:
            return self._emit(Decision(t_ms, "ignored", None, 0.0, [], "sequence not in vocabulary"))
        cmd, conf, why = self.system1.decide(self.context, cands)
        chosen = next((c for c in cands if c.command == cmd), cands[0])
        cand = Candidate(cmd, conf, chosen.sequence)
        if conf >= self.cfg.exec_threshold and not self.vocab.always_confirm(cmd):
            return self._execute(cand, t_ms, "execute", why, via="system1")
        if conf >= self.cfg.confirm_threshold:
            return self._request_confirm(cand, cands, t_ms, why, via="system1")
        if self.system2 is not None and self.cfg.use_system2:
            r = self.system2.resolve(self.context, cands, why)
            if r.command is not None and r.command in self.vocab.commands and r.confidence >= self.cfg.confirm_threshold:
                seq = next((c.sequence for c in cands if c.command == r.command), chosen.sequence)
                return self._request_confirm(Candidate(r.command, r.confidence, seq), cands, t_ms, f"system2: {r.rationale}", via="system2")
            why = f"{why}; system2: {r.rationale}"
        return self._emit(Decision(t_ms, "rejected", cmd, conf, cands, why))
