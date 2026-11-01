"""The command envelope that leaves the decision engine and reaches the watch.

This is the seam for Ferrum (or any other AI-to-microcontroller layer): everything upstream of
here is signal processing and decision making; everything downstream is "deliver this JSON
object to the device and report an ack". Keep the envelope boring and versioned.
"""
from __future__ import annotations

import json
import uuid
from dataclasses import asdict, dataclass, field

SCHEMA = "ferrum.command.v1"

# Documented action names used by the default vocabulary. A watch firmware implements a subset
# and acks unknown actions with ok=false.
KNOWN_ACTIONS: dict[str, str] = {
    "ui.select": "activate the focused item",
    "ui.next": "move focus forward",
    "ui.prev": "move focus backward",
    "ui.back": "go back one screen",
    "ui.home": "return to the watch face",
    "text.reply": "send a canned text reply; args: text",
    "app.open": "open an app; args: app",
    "timer.start": "start a countdown; args: seconds",
    "media.play_pause": "toggle media playback",
    "audio.mute": "mute notifications / ringer",
    "call.start": "place a call; args: contact",
    "display.show": "show a message; args: text, ms",
    "notification.dismiss": "dismiss the current notification",
    "sos.trigger": "emergency action (always confirmed first)",
    "haptic.pulse": "vibrate; args: pattern (single | double | buzz)",
}


@dataclass
class FerrumCommand:
    action: str
    args: dict = field(default_factory=dict)
    confidence: float = 1.0
    via: str = "engine"              # system1 | system2 | user | engine
    command: str | None = None       # vocabulary command name, when the action came from one
    ts_ms: float = 0.0               # decision time on the sample clock
    id: str = field(default_factory=lambda: uuid.uuid4().hex[:12])
    source: str = "think2watch"
    schema: str = SCHEMA

    def to_dict(self) -> dict:
        return asdict(self)

    def to_json(self) -> str:
        return json.dumps(self.to_dict(), separators=(",", ":"), ensure_ascii=False)

    @classmethod
    def from_json(cls, s: str | bytes) -> "FerrumCommand":
        d = json.loads(s)
        return cls(**{k: d[k] for k in cls.__dataclass_fields__ if k in d})

    @classmethod
    def from_decision(cls, decision, vocab) -> "FerrumCommand":
        fa = vocab.ferrum_action(decision.command)
        return cls(
            action=fa["action"], args=fa["args"], confidence=float(decision.confidence),
            via=decision.via, command=decision.command, ts_ms=float(decision.t_ms),
        )


@dataclass
class FerrumAck:
    ok: bool
    detail: str = ""
    latency_ms: float = 0.0
