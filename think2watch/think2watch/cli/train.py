"""Train the gesture classifier from data/raw/<label>/*.csv.

    python -m think2watch.cli.train --data data/raw --out models/gesture.joblib
"""
from __future__ import annotations

import argparse
from collections import Counter

import numpy as np

from ..emg.features import feature_names
from ..model.dataset import load_dataset
from ..model.gesture_clf import GestureClassifier, cross_validate
from .common import add_config_args, load_config


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--data", default="data/raw")
    ap.add_argument("--out", default="models/gesture.joblib")
    ap.add_argument("--kind", choices=["logreg", "rf", "svm"], default="logreg")
    ap.add_argument("--folds", type=int, default=5)
    add_config_args(ap)
    args = ap.parse_args(argv)
    cfg = load_config(args)

    X, y, files = load_dataset(args.data, cfg.signal)
    counts = Counter(y.tolist())
    print("examples per gesture: " + ", ".join(f"{k}={v}" for k, v in sorted(counts.items())))
    if min(counts.values()) < 5:
        print("warning: fewer than 5 examples for some gesture; record more before trusting the numbers")

    acc, cm, labels = cross_validate(X, y, kind=args.kind, folds=args.folds)
    print(f"\n{args.folds}-fold cross-validated accuracy: {acc:.3f}")
    w = max(len(l) for l in labels) + 1
    print(" " * w + "".join(f"{l[:7]:>8}" for l in labels) + "   (rows = true, cols = predicted)")
    for l, row in zip(labels, cm):
        print(f"{l:<{w}}" + "".join(f"{v:>8d}" for v in row))

    clf = GestureClassifier(kind=args.kind).fit(X, y)
    clf.feature_names = feature_names((X.shape[1] - 4) // 7)
    clf.meta = {"cv_accuracy": acc, "n_examples": int(len(y)), "signal": cfg.signal.__dict__, "files": len(files)}
    path = clf.save(args.out)
    print(f"\nsaved {path}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
