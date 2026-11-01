import numpy as np

from think2watch.emg.features import (FEATURE_NAMES, SEGMENT_EXTRA, count_pulses, feature_names,
                                      segment_features, window_features)


def test_window_feature_shape_and_names():
    x = np.random.default_rng(0).standard_normal((200, 2)) * 20
    f = window_features(x)
    assert f.shape == (7 * 2,)
    assert feature_names(2, segment=False) == [f"{n}_ch{c}" for n in FEATURE_NAMES for c in range(2)]
    assert feature_names(2)[-4:] == list(SEGMENT_EXTRA)


def test_amplitude_scaling():
    x = np.random.default_rng(1).standard_normal(500) * 30
    a, b = window_features(x), window_features(2 * x)
    # mav, rms, wl scale linearly; var quadratically
    assert np.allclose(b[[0, 1, 2]], 2 * a[[0, 1, 2]])
    assert np.isclose(b[6], 4 * a[6])


def test_dc_offset_is_removed():
    x = np.random.default_rng(2).standard_normal(500) * 10
    assert np.allclose(window_features(x), window_features(x + 2048.0))


def test_count_pulses_two_bumps():
    t = np.linspace(0, 1, 1000)
    env = np.exp(-((t - 0.3) / 0.05) ** 2) + np.exp(-((t - 0.7) / 0.05) ** 2)
    assert count_pulses(env, 0.5, 40) == 2
    assert count_pulses(np.exp(-((t - 0.5) / 0.1) ** 2), 0.5, 40) == 1
    assert count_pulses(np.zeros(100), 0.5, 10) == 0


def test_segment_features_length_and_pulses():
    fs = 1000
    t = np.arange(600) / fs
    env = np.exp(-((t - 0.15) / 0.04) ** 2) + np.exp(-((t - 0.45) / 0.04) ** 2)
    x = env * np.random.default_rng(3).standard_normal(600) * 200
    f = segment_features(x, fs)
    assert f.shape == (7 + 4,)
    assert np.isclose(f[7], 0.6)        # duration in seconds
    assert f[10] == 2                   # two pulses
