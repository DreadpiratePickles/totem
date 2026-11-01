import pytest

from think2watch.config import EngineConfig
from think2watch.engine import (ArgmaxBackend, Candidate, Context, DecisionEngine, GestureEvent,
                                System2, System2Result, Vocabulary)
from think2watch.engine.laya_backend import LayaBackend, QUESTION_ID


def probs(top, p=0.95, vocab=None):
    gestures = (vocab or Vocabulary.default()).gestures
    rest = (1 - p) / (len(gestures) - 1)
    return {g: (p if g == top else rest) for g in gestures}


@pytest.fixture
def vocab():
    return Vocabulary.default()


def test_vocabulary_lookups(vocab):
    assert vocab.lookup(("fist",)) == "select"
    assert vocab.lookup(("fist", "flex")) == "yes"
    assert vocab.lookup(("pinch", "pinch")) is None
    assert vocab.has_longer(("fist",)) and not vocab.has_longer(("fist", "flex"))
    assert vocab.is_valid_prefix(("double",)) and not vocab.is_valid_prefix(("pinch", "pinch"))
    assert vocab.ferrum_action("yes") == {"action": "text.reply", "args": {"text": "Yes"}}
    assert vocab.always_confirm("emergency") and not vocab.always_confirm("yes")
    assert "fist flex" in vocab.describe()


def test_two_gesture_word_executes_immediately(vocab):
    eng = DecisionEngine(vocab, EngineConfig())
    assert eng.on_gesture(GestureEvent(1000, probs("fist"))) == []
    out = eng.on_gesture(GestureEvent(1500, probs("flex")))
    assert len(out) == 1 and out[0].path == "execute" and out[0].command == "yes"
    assert out[0].confidence > 0.85
    assert list(eng.context.recent)[-1][1] == "yes"


def test_single_gesture_resolves_after_pause(vocab):
    cfg = EngineConfig(sequence_timeout_ms=900)
    eng = DecisionEngine(vocab, cfg)
    eng.on_gesture(GestureEvent(1000, probs("flex")))
    assert eng.tick(1800) == []
    assert eng.tick(1850, busy=True) == []            # muscle active again: hold the timer
    out = eng.tick(1900)
    assert [d.path for d in out] == ["execute"] and out[0].command == "next"


def test_critical_command_requires_confirmation(vocab):
    eng = DecisionEngine(vocab, EngineConfig())
    eng.on_gesture(GestureEvent(1000, probs("double")))
    out = eng.on_gesture(GestureEvent(1500, probs("double")))
    assert out[0].path == "confirm_request" and out[0].command == "emergency"
    assert eng.pending is not None
    out = eng.on_gesture(GestureEvent(2000, probs("fist")))
    assert out[0].path == "confirmed" and out[0].command == "emergency" and out[0].via == "user"
    assert eng.pending is None


def test_cancel_and_timeout_of_confirmation(vocab):
    eng = DecisionEngine(vocab, EngineConfig(confirm_timeout_ms=4000))
    eng.on_gesture(GestureEvent(1000, probs("double")))
    eng.on_gesture(GestureEvent(1500, probs("double")))
    out = eng.on_gesture(GestureEvent(2000, probs("pinch")))
    assert out[0].path == "rejected" and "cancelled" in out[0].rationale
    eng.on_gesture(GestureEvent(5000, probs("double")))
    eng.on_gesture(GestureEvent(5500, probs("double")))
    out = eng.tick(9600)
    assert out[0].path == "rejected" and "timed out" in out[0].rationale


def test_medium_confidence_asks_and_low_confidence_rejects(vocab):
    eng = DecisionEngine(vocab, EngineConfig())
    g = vocab.gestures
    ambiguous = {x: 0.0 for x in g}; ambiguous.update({"fist": 0.70, "flex": 0.30})
    eng.on_gesture(GestureEvent(1000, ambiguous))
    out = eng.on_gesture(GestureEvent(1500, probs("flex")))
    assert out[0].path == "confirm_request" and out[0].command == "yes"
    assert 0.55 <= out[0].confidence < 0.80
    eng2 = DecisionEngine(vocab, EngineConfig())
    coin = {x: 0.0 for x in g}; coin.update({"fist": 0.5, "flex": 0.5})
    eng2.on_gesture(GestureEvent(1000, coin))
    out = eng2.on_gesture(GestureEvent(1500, probs("flex")))
    assert out[0].path == "rejected"


def test_unknown_sequence_is_ignored(vocab):
    eng = DecisionEngine(vocab, EngineConfig())
    eng.on_gesture(GestureEvent(1000, probs("pinch", 0.99)))
    out = eng.on_gesture(GestureEvent(1500, probs("pinch", 0.99)))
    assert out and out[0].path in ("ignored", "rejected") and out[0].confidence < 0.55


def test_context_prior_breaks_ties(vocab):
    be = ArgmaxBackend(vocab)
    cands = [Candidate("text", 0.5, ("extend", "extend")), Candidate("dismiss", 0.5, ("double", "extend"))]
    cmd, conf, why = be.decide(Context(screen="notification"), cands)
    assert cmd == "dismiss" and conf > 0.5
    cmd, _, _ = be.decide(Context(screen="home"), cands)
    assert cmd == "text"   # first in list wins an exact tie


class _ProposeSystem2(System2):
    name = "test"

    def resolve(self, ctx, candidates, why):
        return System2Result("dismiss", 0.7, "notification is open, dismiss fits")


def test_system2_only_ever_requests_confirmation(vocab):
    cfg = EngineConfig(use_system2=True)
    eng = DecisionEngine(vocab, cfg, system2=_ProposeSystem2(), context=Context(screen="home"))
    g = vocab.gestures
    coin = {x: 0.0 for x in g}; coin.update({"extend": 0.5, "double": 0.5})
    eng.on_gesture(GestureEvent(1000, coin))
    out = eng.on_gesture(GestureEvent(1500, probs("extend")))
    assert out[0].path == "confirm_request" and out[0].via == "system2" and out[0].command == "dismiss"


class _FakeLaya:
    """Stands in for laya.load(...): answers the choice question with a fixed distribution."""

    def __init__(self, favourite):
        self.favourite = favourite
        self.calls = []

    def predict(self, state, questions):
        self.calls.append((state, questions))
        labels = list(questions[QUESTION_ID]["criteria"])
        p = {l: 0.05 for l in labels}
        p[self.favourite] = 1 - 0.05 * (len(labels) - 1)
        return {"answers": {QUESTION_ID: {"choice": self.favourite, "answer_confidence": p[self.favourite],
                                           "confidence": 0.8, "probabilities": p}},
                "routing": {"model": "english"}}


def test_laya_backend_fuses_decoder_and_model(vocab):
    fake = _FakeLaya("dismiss")
    be = LayaBackend(vocab, agent=fake)
    cands = [Candidate("text", 0.55, ("extend", "extend")), Candidate("dismiss", 0.45, ("double", "extend"))]
    cmd, conf, why = be.decide(Context(screen="notification", notes={"notification": "Sam: dinner?"}), cands)
    assert cmd == "dismiss" and 0.5 < conf < 1.0
    state, q = fake.calls[0]
    assert "Sam: dinner?" in state and set(q[QUESTION_ID]["criteria"]) == {"text", "dismiss", "none"}
    fake_none = _FakeLaya("none")
    cmd, conf, _ = LayaBackend(vocab, agent=fake_none).decide(Context(), cands)
    assert conf < 0.3
