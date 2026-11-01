"""Full pipeline on synthetic data, no hardware needed.

    python -m think2watch.cli.demo
    python -m think2watch.cli.demo --n-test 40 --channels 2 --verbose
"""
from __future__ import annotations

import argparse

from ..demo import run_demo
from ..engine.factory import make_system1
from ..engine.vocabulary import Vocabulary
from ..ferrum.bridge import make_bridge
from .common import add_config_args, add_engine_args, load_config


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--n-train", type=int, default=40, help="simulated bursts per gesture for training")
    ap.add_argument("--n-test", type=int, default=30, help="scripted commands to decode")
    ap.add_argument("--seed", type=int, default=0)
    ap.add_argument("--kind", choices=["logreg", "rf", "svm"], default="logreg")
    ap.add_argument("--bridge", default="mock")
    ap.add_argument("--verbose", action="store_true")
    add_config_args(ap)
    add_engine_args(ap)
    args = ap.parse_args(argv)
    cfg = load_config(args)
    if args.system1:
        cfg.engine.system1_backend = args.system1
    vocab = Vocabulary.resolve(cfg.vocab)
    s1 = make_system1(cfg.engine.system1_backend, vocab, cfg.engine)
    report = run_demo(cfg, vocab, n_train=args.n_train, n_test=args.n_test, seed=args.seed,
                      system1=s1, bridge=make_bridge(args.bridge), verbose=args.verbose, kind=args.kind)
    print(report.summary())
    return 0 if report.accuracy >= 0.8 else 1


if __name__ == "__main__":
    raise SystemExit(main())
