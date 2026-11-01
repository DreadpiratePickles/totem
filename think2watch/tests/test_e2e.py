from think2watch.config import Config
from think2watch.demo import run_demo
from think2watch.ferrum import MockBridge


def test_demo_end_to_end_single_channel():
    bridge = MockBridge()
    r = run_demo(Config(), n_train=25, n_test=20, seed=1, bridge=bridge)
    assert r.cv_accuracy >= 0.9, r.summary()
    assert r.accuracy >= 0.85, r.summary()
    assert r.unmatched_segments == 0
    # every executed command reached the bridge as a ferrum command
    assert len([c for c in bridge.sent if c.command]) == len(r.got)


def test_demo_two_channels():
    cfg = Config()
    cfg.signal.n_channels = 2
    r = run_demo(cfg, n_train=20, n_test=12, seed=3)
    assert r.accuracy >= 0.85, r.summary()
