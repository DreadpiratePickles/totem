"""System 2 via Claude: deliberate over an ambiguous gesture sequence using the full context.

Called only when System 1 is unsure (confidence below the confirm threshold). It gets the
vocabulary cheat sheet, the watch context, and the decoder's candidates with their probabilities,
and returns ONE command (or "none") with a confidence and a one-line rationale as structured JSON.
The engine never executes a System 2 answer directly: it always goes through the confirm step.

Requires `pip install anthropic` and ANTHROPIC_API_KEY (or an `ant auth login` profile).
Server-side refusal fallbacks are enabled by default so a policy decline is retried on a fallback
model inside the same call; drop `fallbacks` if you do not want that.
"""
from __future__ import annotations

import json

from .system1 import Candidate, Context
from .system2 import System2, System2Result
from .vocabulary import Vocabulary

SYSTEM_PROMPT = """You resolve ambiguous input from a muscle-gesture interface that controls a smartwatch.
A fast decoder could not decide between a few candidate commands. Using the watch context, the recent
command history and the candidates' probabilities, pick the single command the user most plausibly meant,
or "none" if nothing fits. Be conservative: a wrong command costs more than asking the user again.
Answer only with the JSON object described by the schema."""

RESULT_SCHEMA = {
    "type": "object",
    "properties": {
        "command": {"type": "string", "description": "a candidate command name, or 'none'"},
        "confidence": {"type": "number", "minimum": 0, "maximum": 1},
        "rationale": {"type": "string", "description": "one sentence"},
    },
    "required": ["command", "confidence", "rationale"],
    "additionalProperties": False,
}


def build_prompt(vocab: Vocabulary, ctx: Context, candidates: list[Candidate], system1_rationale: str) -> str:
    cands = "\n".join(
        f"- {c.command}: p={c.prob:.2f}, decoded gestures '{' '.join(c.sequence)}', does: {vocab.commands[c.command].get('desc', '')}"
        for c in candidates
    )
    return (
        f"{vocab.describe()}\n\n"
        f"Context: {ctx.describe()}\n"
        f"System 1 said: {system1_rationale}\n\n"
        f"Candidates:\n{cands}\n\n"
        "Which command did the user intend? Reply with the JSON object only."
    )


class ClaudeSystem2(System2):
    name = "claude"

    def __init__(self, vocab: Vocabulary, model: str = "claude-opus-5-5", effort: str = "low",
                 client=None, use_fallbacks: bool = True, timeout: float = 20.0):
        self.vocab = vocab
        self.model = model
        self.effort = effort
        self.use_fallbacks = use_fallbacks
        if client is None:
            import anthropic  # optional dependency

            client = anthropic.Anthropic(timeout=timeout)
        self.client = client

    def resolve(self, ctx: Context, candidates: list[Candidate], system1_rationale: str) -> System2Result:
        if not candidates:
            return System2Result(None, 0.0, "no candidates")
        kwargs = dict(
            model=self.model,
            max_tokens=1024,
            system=SYSTEM_PROMPT,
            messages=[{"role": "user", "content": build_prompt(self.vocab, ctx, candidates, system1_rationale)}],
            output_config={"effort": self.effort, "format": {"type": "json_schema", "schema": RESULT_SCHEMA}},
        )
        if self.use_fallbacks:
            kwargs["betas"] = ["server-side-fallback-2026-07-01"]
            kwargs["fallbacks"] = "default"
        try:
            resp = self.client.beta.messages.create(**kwargs)
        except Exception as e:  # network / auth / rate limit: System 2 is best-effort
            return System2Result(None, 0.0, f"system2 unavailable: {type(e).__name__}: {e}")
        if getattr(resp, "stop_reason", None) == "refusal":
            return System2Result(None, 0.0, "system2 refused")
        text = next((b.text for b in resp.content if getattr(b, "type", "") == "text"), None)
        if not text:
            return System2Result(None, 0.0, "system2 returned no text")
        try:
            d = json.loads(text)
        except json.JSONDecodeError:
            return System2Result(None, 0.0, "system2 returned invalid JSON")
        cmd = str(d.get("command", "none"))
        conf = max(0.0, min(1.0, float(d.get("confidence", 0.0))))
        why = str(d.get("rationale", ""))[:200]
        allowed = {c.command for c in candidates}
        if cmd not in allowed:
            return System2Result(None, 0.0, f"system2: none ({why})" if cmd == "none" else f"system2 proposed non-candidate {cmd!r}")
        return System2Result(cmd, conf, why)
