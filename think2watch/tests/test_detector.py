import numpy as np

from think2watch.config import SignalConfig
from think2watch.emg.collect import collect_segments
from think2watch.emg.sim import GESTURE_SIGNATURES, SimSource, label_segments
from think2watch.emg.windowing import SegmentDetector, moving_rms, sliding_windows


def test_sliding_windows_and_moving_rms():
    x = np.arange(10.0)[:, None]
    w = sliding_windows(x, 4, 2)
    assert w.shape == (4, 4, 1) and w[1, 0, 0] == 2
    r = moving_rms(np.ones((20, 1)) * 3, 5)
    assert np.allclose(r, 3)


def test_detector_finds_every_scripted_burst():
    cfg = SignalConfig()
    script = list(GESTURE_SIGNATURES) * 3
    src = SimSource(cfg, script=script, seed=5, gap_ms=(800, 1300))
    segs, det = collect_segments(src, cfg)
    labels = label_segments(segs, src.events)
    assert det.calibrated
    assert len(segs) == len(script), (len(segs), len(script))
    assert labels == script
    assert det.dropped_long == 0
    for s in segs:
        assert cfg.min_segment_ms <= s.duration_ms <= cfg.max_segment_ms


def test_held_contraction_is_dropped_and_rearms():
    cfg = SignalConfig()
    fs = cfg.sample_rate_hz
    rng = np.random.default_rng(0)
    rest = lambda ms: 2048 + 6 * rng.standard_normal((int(ms * fs / 1000), 1))
    hold = 2048 + 400 * rng.standard_normal((int(2.5 * fs), 1))          # 2.5 s > max_segment_ms
    tap = 2048 + 300 * rng.standard_normal((int(0.3 * fs), 1))
    stream = np.vstack([rest(1500), hold, rest(1000), tap, rest(1000)])
    det = SegmentDetector(cfg)
    segs = []
    for k in range(0, stream.shape[0], 20):
        segs += det.feed(stream[k : k + 20])
    assert det.dropped_long == 1
    assert len(segs) == 1 and 250 < segs[0].duration_ms < 450
