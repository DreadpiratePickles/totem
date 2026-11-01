import numpy as np

from think2watch.config import SignalConfig
from think2watch.emg.bridge_source import METHOD_FRAME, METHOD_START, BridgeSource
from think2watch.emg.sources import encode_frame


class _FakeBridge:
    """Stands in for arduino.app_utils.Bridge."""

    def __init__(self):
        self.provided = {}
        self.notified = []

    def provide(self, name, fn):
        self.provided[name] = fn

    def unprovide(self, name):
        self.provided.pop(name, None)

    def notify(self, name, *args):
        self.notified.append((name, args))


def test_bridge_source_receives_pushed_frames_and_reads_in_order():
    fb = _FakeBridge()
    src = BridgeSource(SignalConfig(), bridge=fb, read_timeout=0.2)
    assert METHOD_FRAME in fb.provided
    assert fb.notified[0][0] == METHOD_START and fb.notified[0][1] == (1000, 1)
    frames = [np.full((64, 1), i, dtype=int) for i in range(3)]
    for i, f in enumerate(frames):
        fb.provided[METHOD_FRAME](encode_frame(f, seq=i))          # as the MCU would, bytes
    fb.provided[METHOD_FRAME](list(encode_frame(frames[0], seq=3)))  # msgpack may hand a list of ints
    out = src.read(100)
    assert out.shape == (100, 1) and out[0, 0] == 0 and out[64, 0] == 1
    out = src.read(1000)
    assert out.shape == (156, 1)            # the rest, then timeout
    assert src.read(10).shape == (0, 1)      # nothing left
    assert src.dropped_frames == 0 and src.bad_frames == 0
    src.close()
    assert METHOD_FRAME not in fb.provided
