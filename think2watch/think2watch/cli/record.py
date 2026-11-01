"""Record labelled gesture bursts.

    python -m think2watch.cli.record --source serial:/dev/ttyACM0 --label fist --reps 20
    python -m think2watch.cli.record --source sim:gestures=fist --label fist --reps 10   # dry run

Each detected burst is saved as data/raw/<label>/NNN.csv (DC-removed ADC counts); the whole
session is also saved as data/raw/<label>/session_<stamp>_raw.csv for reprocessing.
"""
from __future__ import annotations

import argparse
import time
from pathlib import Path

import numpy as np

from ..emg.io import save_csv_samples
from ..emg.sources import open_source
from ..emg.windowing import SegmentDetector
from .common import add_config_args, load_config


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--source", default="serial:/dev/ttyACM0")
    ap.add_argument("--label", required=True)
    ap.add_argument("--reps", type=int, default=20)
    ap.add_argument("--out", default="data/raw")
    ap.add_argument("--timeout-ms", type=int, default=4000, help="give up on a rep after this long")
    ap.add_argument("--rest-ms", type=int, default=700, help="pause after each saved burst")
    add_config_args(ap)
    args = ap.parse_args(argv)
    cfg = load_config(args)
    sc = cfg.signal

    out_dir = Path(args.out) / args.label
    out_dir.mkdir(parents=True, exist_ok=True)
    existing = len([p for p in out_dir.glob("*.csv") if not p.name.endswith("_raw.csv")])
    chunk_n = sc.ms_to_samples(20)
    raw: list[np.ndarray] = []

    with open_source(args.source, sc, realtime=args.source.startswith(("sim", "csv"))) as src:
        det = SegmentDetector(sc)
        print(f"Relax the arm. Calibrating resting level for {sc.calibration_ms} ms ...")
        while not det.calibrated:
            c = src.read(chunk_n)
            if c.shape[0] == 0:
                print("source ended before calibration finished"); return 1
            raw.append(c); det.feed(c)
        print(f"  resting rms = {det.resting_rms:.1f} counts, onset threshold = {det.onset_level:.1f} counts")

        saved = 0
        for rep in range(args.reps):
            print(f"\n>>> GO: {args.label}   ({rep + 1}/{args.reps})")
            deadline = det.n_seen + sc.ms_to_samples(args.timeout_ms)
            seg = None
            while seg is None and det.n_seen < deadline:
                c = src.read(chunk_n)
                if c.shape[0] == 0:
                    break
                raw.append(c)
                segs = det.feed(c)
                if segs:
                    seg = segs[0]
            if seg is None:
                print("    no burst detected, skipping (too weak? raise gain / lower --onset)"); continue
            path = out_dir / f"{existing + saved:03d}.csv"
            save_csv_samples(path, seg.data, sc.sample_rate_hz,
                             {"label": args.label, "duration_ms": round(seg.duration_ms, 1), "dc": round(float(det.dc[0]), 1)})
            saved += 1
            print(f"    saved {path.name}: {seg.duration_ms:.0f} ms, peak {np.abs(seg.data).max():.0f} counts")
            rest_until = det.n_seen + sc.ms_to_samples(args.rest_ms)
            while det.n_seen < rest_until:
                c = src.read(chunk_n)
                if c.shape[0] == 0:
                    break
                raw.append(c); det.feed(c)

    if raw:
        stamp = time.strftime("%Y%m%d_%H%M%S")
        save_csv_samples(out_dir / f"session_{stamp}_raw.csv", np.vstack(raw), sc.sample_rate_hz, {"label": args.label})
    print(f"\nsaved {saved} bursts to {out_dir}  (dropped {det.dropped_long} over-long contractions)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
