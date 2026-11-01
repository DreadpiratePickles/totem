"""System 1 via Laya (Convai Innovations' non-autoregressive decision model).

Laya answers typed questions over a state string in one encoder pass, returning a label and a
calibrated probability instead of generated text. Here the state is the watch context plus the
decoded gesture candidates, and the question is a `choice` over the candidate commands (plus
"none"). Laya's distribution is multiplied with the decoder's probabilities and renormalised, so
the signal and the context both have a vote. Install with `pip install laya`; the checkpoint is
downloaded from the Hugging Face Hub on first use.

API used (from the project README): laya.load(repo, device=...).predict(state, questions) ->
result["answers"][qid] with "choice", "answer_confidence" and (for choice) "probabilities".
"""
from __future__ import annotations

from .system1 import Candidate, Context, System1Backend
from .vocabulary import Vocabulary

QUESTION_ID = "command"


def build_state(vocab: Vocabulary, ctx: Context, candidates: list[Candidate]) -> str:
    cands = "; ".join(
        f"{c.command} (decoder p={c.prob:.2f}, gestures='{' '.join(c.sequence)}')" for c in candidates
    )
    return (
        "A user controls a smartwatch with forearm muscle gestures. "
        f"{ctx.describe()} "
        f"The gesture decoder proposes these commands: {cands}. "
        "Pick the command the user most plausibly intended, or 'none' if the proposal does not fit the situation."
    )


def build_question(vocab: Vocabulary, candidates: list[Candidate]) -> dict:
    criteria = {c.command: vocab.commands[c.command].get("desc", c.command) for c in candidates}
    criteria["none"] = "none of the proposed commands makes sense right now"
    return {
        QUESTION_ID: {
            "type": "choice",
            "instructions": "Which command did the user intend?",
            "criteria": criteria,
        }
    }


def _laya_distribution(answer: dict, labels: list[str]) -> dict[str, float]:
    """Normalise the various shapes Laya may return into {label: p}."""
    probs = answer.get("probabilities")
    if isinstance(probs, dict) and all(l in probs for l in labels):
        return {l: float(probs[l]) for l in labels}
    if isinstance(probs, (list, tuple)) and len(probs) == len(labels):
        return {l: float(p) for l, p in zip(labels, probs)}
    chosen = answer.get("choice")
    p = float(answer.get("answer_confidence", answer.get("confidence", 0.5)) or 0.5)
    rest = (1.0 - p) / max(1, len(labels) - 1)
    return {l: (p if l == chosen else rest) for l in labels}


class LayaBackend(System1Backend):
    name = "laya"

    def __init__(self, vocab: Vocabulary, model: str = "convaiinnovations/laya", device: str | None = None, agent=None):
        self.vocab = vocab
        self.model_id = model
        if agent is None:
            import laya  # lazy: optional dependency

            agent = laya.load(model, device=device) if device else laya.load(model)
        self.agent = agent

    def decide(self, ctx: Context, candidates: list[Candidate]) -> tuple[str, float, str]:
        if not candidates:
            raise ValueError("no candidates")
        labels = [c.command for c in candidates] + ["none"]
        result = self.agent.predict(build_state(self.vocab, ctx, candidates), build_question(self.vocab, candidates))
        answer = result["answers"][QUESTION_ID]
        laya_p = _laya_distribution(answer, labels)
        # Product of experts: decoder evidence x Laya's context judgement, over the real commands.
        fused = {c.command: c.prob * self.vocab.prior(ctx.screen, c.command) * laya_p[c.command] for c in candidates}
        z = sum(fused.values())
        if z <= 0:
            best = max(candidates, key=lambda c: c.prob).command
            return best, 0.0, "laya: zero mass after fusion"
        best = max(fused, key=fused.get)
        mass = min(1.0, sum(c.prob for c in candidates))
        conf = fused[best] / z * mass * (1.0 - laya_p["none"])
        ranked = ", ".join(f"{k}={v / z:.2f}" for k, v in sorted(fused.items(), key=lambda kv: -kv[1]))
        return best, conf, f"laya[{ctx.screen}] choice={answer.get('choice')} none={laya_p['none']:.2f}; fused {ranked}"
