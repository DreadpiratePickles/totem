from __future__ import annotations

import argparse

from ..config import Config
from ..engine.decision import DecisionEngine
from ..engine.factory import make_system1, make_system2
from ..engine.system1 import Context
from ..engine.vocabulary import Vocabulary


def add_config_args(ap: argparse.ArgumentParser) -> None:
    ap.add_argument("--config", help="JSON config file (see Config.save)")
    ap.add_argument("--fs", type=int, help="sample rate in Hz (default 1000)")
    ap.add_argument("--channels", type=int, help="number of EMG channels (default 1)")
    ap.add_argument("--vocab", default=None, help="'default' or a vocabulary JSON path")


def load_config(args) -> Config:
    cfg = Config.load(args.config) if getattr(args, "config", None) else Config()
    if getattr(args, "fs", None):
        cfg.signal.sample_rate_hz = args.fs
    if getattr(args, "channels", None):
        cfg.signal.n_channels = args.channels
    if getattr(args, "vocab", None):
        cfg.vocab = args.vocab
    return cfg


def add_engine_args(ap: argparse.ArgumentParser) -> None:
    ap.add_argument("--system1", choices=["argmax", "laya"], default=None, help="System-1 backend (default argmax)")
    ap.add_argument("--system2", action="store_true", help="enable the Claude System-2 fallback for low-confidence input")
    ap.add_argument("--screen", default="home", help="initial watch screen for context priors")
    ap.add_argument("--exec-threshold", type=float, default=None)
    ap.add_argument("--confirm-threshold", type=float, default=None)


def build_engine(cfg: Config, vocab: Vocabulary, args) -> DecisionEngine:
    if getattr(args, "system1", None):
        cfg.engine.system1_backend = args.system1
    if getattr(args, "system2", False):
        cfg.engine.use_system2 = True
    if getattr(args, "exec_threshold", None) is not None:
        cfg.engine.exec_threshold = args.exec_threshold
    if getattr(args, "confirm_threshold", None) is not None:
        cfg.engine.confirm_threshold = args.confirm_threshold
    s1 = make_system1(cfg.engine.system1_backend, vocab, cfg.engine)
    s2 = make_system2(cfg.engine.use_system2, cfg.engine, vocab)
    return DecisionEngine(vocab, cfg.engine, system1=s1, system2=s2, context=Context(screen=getattr(args, "screen", "home")))
