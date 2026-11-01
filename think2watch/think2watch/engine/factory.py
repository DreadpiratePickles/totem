"""Build System 1 / System 2 backends from names."""
from __future__ import annotations

from ..config import EngineConfig
from .system1 import ArgmaxBackend, System1Backend
from .system2 import System2
from .vocabulary import Vocabulary


def make_system1(name: str, vocab: Vocabulary, cfg: EngineConfig) -> System1Backend:
    if name == "argmax":
        return ArgmaxBackend(vocab)
    if name == "laya":
        from .laya_backend import LayaBackend

        return LayaBackend(vocab, model=cfg.laya_model)
    raise ValueError(f"unknown system1 backend {name!r} (argmax | laya)")


def make_system2(enabled: bool, cfg: EngineConfig, vocab: Vocabulary) -> System2 | None:
    if not enabled:
        return None
    from .claude_system2 import ClaudeSystem2

    return ClaudeSystem2(vocab, model=cfg.system2_model)
