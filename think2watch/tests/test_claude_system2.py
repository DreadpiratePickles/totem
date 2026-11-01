import json
from types import SimpleNamespace

from think2watch.engine import Candidate, Context, Vocabulary
from think2watch.engine.claude_system2 import RESULT_SCHEMA, ClaudeSystem2, build_prompt


class _FakeClient:
    def __init__(self, text, stop_reason="end_turn", raise_exc=None):
        self.calls = []
        self._text = text
        self._stop = stop_reason
        self._exc = raise_exc
        self.beta = SimpleNamespace(messages=SimpleNamespace(create=self._create))

    def _create(self, **kwargs):
        self.calls.append(kwargs)
        if self._exc:
            raise self._exc
        return SimpleNamespace(stop_reason=self._stop, content=[SimpleNamespace(type="text", text=self._text)])


def _cands():
    return [Candidate("text", 0.5, ("extend", "extend")), Candidate("dismiss", 0.5, ("double", "extend"))]


def test_system2_parses_structured_answer_and_sends_schema():
    vocab = Vocabulary.default()
    fake = _FakeClient(json.dumps({"command": "dismiss", "confidence": 0.72, "rationale": "a notification is open"}))
    s2 = ClaudeSystem2(vocab, client=fake)
    r = s2.resolve(Context(screen="notification", notes={"notification": "Sam: dinner?"}), _cands(), "argmax tie")
    assert r.command == "dismiss" and r.confidence == 0.72 and "notification" in r.rationale
    call = fake.calls[0]
    assert call["model"] == "claude-opus-5-5"
    assert call["output_config"]["format"]["schema"] == RESULT_SCHEMA
    assert call["fallbacks"] == "default" and "server-side-fallback-2026-07-01" in call["betas"]
    assert "Sam: dinner?" in call["messages"][0]["content"] and "fist flex" in call["messages"][0]["content"]


def test_system2_rejects_non_candidates_refusals_and_errors():
    vocab = Vocabulary.default()
    assert ClaudeSystem2(vocab, client=_FakeClient(json.dumps({"command": "emergency", "confidence": 0.9, "rationale": ""}))).resolve(Context(), _cands(), "").command is None
    assert ClaudeSystem2(vocab, client=_FakeClient(json.dumps({"command": "none", "confidence": 0.9, "rationale": "unclear"}))).resolve(Context(), _cands(), "").command is None
    assert ClaudeSystem2(vocab, client=_FakeClient("{}", stop_reason="refusal")).resolve(Context(), _cands(), "").command is None
    r = ClaudeSystem2(vocab, client=_FakeClient("", raise_exc=RuntimeError("boom"))).resolve(Context(), _cands(), "")
    assert r.command is None and "unavailable" in r.rationale
    assert ClaudeSystem2(vocab, client=_FakeClient("not json")).resolve(Context(), _cands(), "").command is None


def test_prompt_contains_candidates():
    p = build_prompt(Vocabulary.default(), Context(), _cands(), "tie")
    assert "- text: p=0.50" in p and "- dismiss: p=0.50" in p
