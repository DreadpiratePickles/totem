"""One-shot check that Laya is installed, loads, and answers the think2watch question format.

    pip install laya
    python scripts/check_laya.py            # downloads convaiinnovations/laya (~1.7 GB) on first run

Prints Laya's raw answer so you can see the exact field names your installed version returns,
then runs the LayaBackend fusion on the same candidates.
"""
from __future__ import annotations

import json
import os
import sys
import time

os.environ.setdefault("USE_TF", "0")  # transformers probes TensorFlow at import on some installs

from think2watch.engine import Candidate, Context, Vocabulary  # noqa: E402
from think2watch.engine.laya_backend import LayaBackend, build_question, build_state  # noqa: E402


def main() -> int:
    try:
        import laya
    except ImportError:
        print("laya is not installed: pip install laya"); return 1
    vocab = Vocabulary.default()
    model = sys.argv[1] if len(sys.argv) > 1 else "convaiinnovations/laya"
    t0 = time.perf_counter()
    agent = laya.load(model, device="cpu")
    print(f"loaded {model} in {time.perf_counter() - t0:.1f} s")

    ctx = Context(screen="notification", notes={"notification": "Sam: dinner tonight?"})
    cands = [Candidate("text", 0.52, ("extend", "extend")), Candidate("dismiss", 0.48, ("double", "extend"))]
    state, question = build_state(vocab, ctx, cands), build_question(vocab, cands)
    t0 = time.perf_counter()
    result = agent.predict(state, question)
    print(f"predict in {(time.perf_counter() - t0) * 1000:.0f} ms")
    print("raw answer:", json.dumps(result["answers"], indent=2, default=str))

    be = LayaBackend(vocab, agent=agent)
    cmd, conf, why = be.decide(ctx, cands)
    print(f"\nLayaBackend -> {cmd} conf={conf:.2f}\n  {why}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
