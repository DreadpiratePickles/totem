"""Live loop: sensor -> gestures -> words/commands -> watch.

    python -m think2watch.cli.live --source serial:/dev/ttyACM0 --model models/gesture.joblib --bridge stdout
    python -m think2watch.cli.live --source csv:data/raw/fist/session_x_raw.csv --model models/gesture.joblib
    python -m think2watch.cli.live --source serial:/dev/ttyACM0 --model models/gesture.joblib \
        --bridge serial:/dev/ttyUSB0:115200 --system1 laya --system2
"""
from __future__ import annotations

import argparse

from ..emg.sources import open_source
from ..engine.vocabulary import Vocabulary
from ..ferrum.bridge import make_bridge
from ..model.gesture_clf import GestureClassifier
from ..pipeline import Pipeline
from .common import add_config_args, add_engine_args, build_engine, load_config


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--source", default="serial:/dev/ttyACM0")
    ap.add_argument("--model", default="models/gesture.joblib")
    ap.add_argument("--bridge", default="stdout", help="mock | stdout | serial:PORT[:BAUD] | http://...")
    ap.add_argument("--max-seconds", type=float, default=None)
    ap.add_argument("--fast", action="store_true", help="replay csv/sim sources faster than real time")
    ap.add_argument("--quiet", action="store_true")
    add_config_args(ap)
    add_engine_args(ap)
    args = ap.parse_args(argv)
    cfg = load_config(args)

    vocab = Vocabulary.resolve(cfg.vocab)
    clf = GestureClassifier.load(args.model)
    missing = [g for g in vocab.gestures if g not in clf.classes]
    if missing:
        print(f"warning: model has no training data for gestures {missing}; they can never be decoded")
    engine = build_engine(cfg, vocab, args)
    realtime = args.source.startswith(("sim", "csv")) and not args.fast
    with make_bridge(args.bridge) as bridge, open_source(args.source, cfg.signal, realtime=realtime) as src:
        pipe = Pipeline(cfg, vocab, clf, engine, bridge, src, verbose=not args.quiet)
        try:
            stats = pipe.run(max_ms=args.max_seconds * 1000 if args.max_seconds else None)
        except KeyboardInterrupt:
            stats = pipe.stats
    print(f"\n{stats.seconds:.1f} s, {stats.segments} bursts, {stats.decisions} decisions, "
          f"{stats.sent} commands sent ({stats.acks_failed} failed acks), {stats.dropped_long} over-long contractions dropped")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
