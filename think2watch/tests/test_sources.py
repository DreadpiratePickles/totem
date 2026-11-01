import numpy as np

from think2watch.config import SignalConfig
from think2watch.emg.io import load_csv_samples, save_csv_samples
from think2watch.emg.sim import SimSource
from think2watch.emg.sources import FrameParser, encode_frame, open_source


def test_frame_roundtrip_with_garbage_and_split():
    frames = [np.random.default_rng(i).integers(0, 4096, size=(32, 2)) for i in range(5)]
    stream = b"\x00garbage" + b"".join(encode_frame(f, seq=i) for i, f in enumerate(frames)) + b"E"
    p = FrameParser()
    out = []
    for k in range(0, len(stream), 7):          # feed in awkward 7-byte pieces
        out += p.feed(stream[k : k + 7])
    assert len(out) == 5
    for got, want in zip(out, frames):
        assert np.array_equal(got, want.astype(float))
    assert p.bad_frames == 0 and p.dropped_frames == 0


def test_frame_checksum_and_drop_detection():
    f0, f2 = (np.zeros((4, 1), dtype=int) + 7, np.zeros((4, 1), dtype=int) + 9)
    bad = bytearray(encode_frame(f0, 0)); bad[-2] ^= 0xFF      # corrupt a data byte
    p = FrameParser()
    out = p.feed(bytes(bad) + encode_frame(f0, 0) + encode_frame(f2, 2))
    assert len(out) == 2 and p.bad_frames == 1 and p.dropped_frames == 1


def test_csv_roundtrip(tmp_path):
    data = np.random.default_rng(0).integers(0, 4096, size=(50, 2)).astype(float)
    path = save_csv_samples(tmp_path / "x.csv", data, 1000, {"label": "fist"})
    back, meta = load_csv_samples(path)
    assert np.allclose(back, data) and meta["fs"] == 1000 and meta["label"] == "fist"


def test_sim_source_script_and_events():
    cfg = SignalConfig(n_channels=2)
    src = SimSource(cfg, script=["fist", "pinch"], seed=0, lead_in_ms=200, tail_ms=200)
    total = 0
    while True:
        c = src.read(100)
        if c.shape[0] == 0:
            break
        assert c.shape[1] == 2 and c.min() >= 0 and c.max() <= 4095
        total += c.shape[0]
    assert total > 400
    assert [e.gesture for e in src.events] == ["fist", "pinch"]


def test_open_source_sim_spec():
    src = open_source("sim:seed=3:gestures=fist,flex", SignalConfig())
    assert src.gestures == ["fist", "flex"]
