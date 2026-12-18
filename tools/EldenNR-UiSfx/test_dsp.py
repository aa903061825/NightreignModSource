"""Check channel order, length and quantization using a synthetic stereo signal."""
import numpy as np
import dsp


def test_ulaw():
    t = np.arange(3200) / 32000
    x = np.column_stack((0.5 * np.sin(880 * np.pi * t), 0.2 * np.cos(660 * np.pi * t)))
    encoded = dsp.encode_ulaw_stereo(x)
    assert len(encoded) == x.size
    decoded = dsp.decode_ulaw_stereo(encoded)
    assert decoded.shape == x.shape
    np.testing.assert_allclose(decoded, x, atol=0.015, rtol=0)


if __name__ == "__main__":
    test_ulaw()
    print("Stereo round trip passed")
