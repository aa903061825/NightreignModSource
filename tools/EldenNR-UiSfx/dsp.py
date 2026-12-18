# -*- coding: utf-8 -*-
"""Pure-NumPy stereo audio DSP, acoustic quality gate, and mu-law encoder for EldenNR UI SFX.

Works on the project's default Python (`py -3`) with only numpy + Python stdlib
(plus optional ffmpeg for decoding mp3/ogg/flac inputs).
"""
from __future__ import annotations

import math
import os
import shutil
import struct
import subprocess
import tempfile
import wave
from pathlib import Path
from typing import Any

import numpy as np

WORK_RATE = 48000
PACK_RATE = 32000
MU = 127.0
LOG1P_MU = math.log1p(MU)

# Interaction loudness tiers (inspired by game-sound-design hierarchy + EldenNR calibration).
# Peak is linear [0, 1]; rms_max_dbfs prevents sustained tonal cues from shouting louder than transients;
# tonal_narrow_max caps single 50 Hz narrowband energy share in 1–6.5 kHz (catches piercing glass/bell rings).
TIERS: dict[str, dict[str, float]] = {
    "hover":    {"peak_min": 0.14, "peak_max": 0.34, "peak_target": 0.25, "rms_max_dbfs": -24.0, "dur_max": 0.25, "onset_max_ms": 10.0, "harsh_max": 0.45, "tonal_narrow_max": 0.18},
    "step":     {"peak_min": 0.24, "peak_max": 0.48, "peak_target": 0.38, "rms_max_dbfs": -22.0, "dur_max": 0.40, "onset_max_ms": 10.0, "harsh_max": 0.45, "tonal_narrow_max": 0.18},
    "tab":      {"peak_min": 0.34, "peak_max": 0.58, "peak_target": 0.48, "rms_max_dbfs": -21.0, "dur_max": 0.90, "onset_max_ms": 14.0, "harsh_max": 0.42, "tonal_narrow_max": 0.16},
    "toggle":   {"peak_min": 0.32, "peak_max": 0.58, "peak_target": 0.46, "rms_max_dbfs": -21.0, "dur_max": 0.70, "onset_max_ms": 12.0, "harsh_max": 0.42, "tonal_narrow_max": 0.16},
    "confirm":  {"peak_min": 0.40, "peak_max": 0.68, "peak_target": 0.54, "rms_max_dbfs": -20.5, "dur_max": 1.60, "onset_max_ms": 14.0, "harsh_max": 0.42, "tonal_narrow_max": 0.16},
    "ceremony": {"peak_min": 0.48, "peak_max": 0.82, "peak_target": 0.68, "rms_max_dbfs": -18.0, "dur_max": 3.50, "onset_max_ms": 40.0, "harsh_max": 0.42, "tonal_narrow_max": 0.20},
    "raw":      {"peak_min": 0.05, "peak_max": 0.99, "peak_target": 0.65, "rms_max_dbfs": -10.0, "dur_max": 10.0, "onset_max_ms": 80.0, "harsh_max": 0.55, "tonal_narrow_max": 1.00},
}


def db(v: float) -> float:
    return 10.0 ** (v / 20.0)


def to_dbfs(v: float) -> float:
    return 20.0 * math.log10(max(abs(float(v)), 1e-9))


def find_ffmpeg() -> str | None:
    for cand in (
        shutil.which("ffmpeg"),
    ):
        if cand and Path(cand).is_file():
            return str(cand)
    return None


def _read_wav_bytes(path: Path) -> tuple[np.ndarray, int]:
    """Read PCM16 / PCM24 / PCM32 / IEEE float32 WAV into float64 stereo [-1, 1]."""
    data = path.read_bytes()
    if len(data) < 44 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise ValueError(f"Not a RIFF/WAVE file: {path}")
    pos = 12
    fmt_tag = channels = sample_rate = bits = 0
    pcm_raw = b""
    while pos + 8 <= len(data):
        cid = data[pos : pos + 4]
        csz = struct.unpack_from("<I", data, pos + 4)[0]
        cstart = pos + 8
        cend = min(len(data), cstart + csz)
        if cid == b"fmt ":
            fmt_tag, channels, sample_rate, _, _, bits = struct.unpack_from("<HHIIHH", data, cstart)
            if fmt_tag == 0xFFFE and csz >= 40:
                subfmt = struct.unpack_from("<H", data, cstart + 24)[0]
                fmt_tag = subfmt
        elif cid == b"data":
            pcm_raw = data[cstart:cend]
        pos = cstart + csz + (csz & 1)
    if not sample_rate or not channels or not pcm_raw:
        raise ValueError(f"Incomplete WAV chunks in {path}")
    if fmt_tag == 1 and bits == 16:
        arr = np.frombuffer(pcm_raw[: len(pcm_raw) - (len(pcm_raw) % (2 * channels))], "<i2")
        x = arr.reshape(-1, channels).astype(np.float64) / 32768.0
    elif fmt_tag == 1 and bits == 24:
        frame_bytes = 3 * channels
        n_frames = len(pcm_raw) // frame_bytes
        raw = np.frombuffer(pcm_raw[: n_frames * frame_bytes], dtype=np.uint8).reshape(n_frames * channels, 3)
        vals = (raw[:, 0].astype(np.int32) | (raw[:, 1].astype(np.int32) << 8) | (raw[:, 2].astype(np.int32) << 16))
        vals = np.where(vals >= 0x800000, vals - 0x1000000, vals)
        x = vals.reshape(n_frames, channels).astype(np.float64) / 8388608.0
    elif fmt_tag == 1 and bits == 32:
        arr = np.frombuffer(pcm_raw[: len(pcm_raw) - (len(pcm_raw) % (4 * channels))], "<i4")
        x = arr.reshape(-1, channels).astype(np.float64) / 2147483648.0
    elif fmt_tag == 3 and bits == 32:
        arr = np.frombuffer(pcm_raw[: len(pcm_raw) - (len(pcm_raw) % (4 * channels))], "<f4")
        x = arr.reshape(-1, channels).astype(np.float64)
    else:
        raise ValueError(f"Unsupported WAV format tag={fmt_tag} bits={bits} in {path}")
    if channels == 1:
        x = np.repeat(x, 2, axis=1)
    elif channels > 2:
        x = x[:, :2]
    return x, int(sample_rate)


def load_audio(path: str | Path, target_rate: int = WORK_RATE) -> np.ndarray:
    """Load WAV (or mp3/ogg/flac via ffmpeg) as float64 stereo [N, 2] at target_rate."""
    p = Path(path)
    if p.suffix.lower() == ".wav":
        x, sr = _read_wav_bytes(p)
    else:
        ff = find_ffmpeg()
        if not ff:
            raise RuntimeError(f"Cannot decode {p.suffix} without ffmpeg")
        with tempfile.TemporaryDirectory() as td:
            tmp_wav = Path(td) / "dec.wav"
            subprocess.run(
                [ff, "-y", "-hide_banner", "-loglevel", "error", "-i", str(p), "-ac", "2", "-ar", str(target_rate), "-c:a", "pcm_s16le", str(tmp_wav)],
                check=True,
            )
            x, sr = _read_wav_bytes(tmp_wav)
    if sr != target_rate:
        x = resample(x, sr, target_rate)
    return x


def write_wav16(path: str | Path, x: np.ndarray, rate: int = WORK_RATE) -> None:
    p = Path(path)
    p.parent.mkdir(parents=True, exist_ok=True)
    if x.ndim == 1:
        x = np.repeat(x[:, None], 2, axis=1)
    pcm = np.clip(np.round(x * 32767.0), -32767, 32767).astype("<i2")
    with wave.open(str(p), "wb") as wf:
        wf.setnchannels(int(x.shape[1]))
        wf.setsampwidth(2)
        wf.setframerate(int(rate))
        wf.writeframes(pcm.tobytes())


def resample(x: np.ndarray, src_rate: int, dst_rate: int) -> np.ndarray:
    if src_rate == dst_rate or len(x) == 0:
        return x.copy()
    n_in = len(x)
    n_out = max(16, int(round(n_in * dst_rate / src_rate)))
    out = np.empty((n_out, x.shape[1]), dtype=np.float64)
    for c in range(x.shape[1]):
        F = np.fft.rfft(x[:, c])
        F_out = np.zeros(n_out // 2 + 1, dtype=np.complex128)
        m = min(len(F), len(F_out))
        F_out[:m] = F[:m] * (n_out / n_in)
        out[:, c] = np.fft.irfft(F_out, n=n_out)
    return out


def pitch_shift(x: np.ndarray, cents: float) -> np.ndarray:
    if abs(cents) < 1e-3 or len(x) < 4:
        return x.copy()
    speed = 2.0 ** (cents / 1200.0)
    t = np.arange(0.0, len(x) - 1, speed)
    idx = np.arange(len(x), dtype=np.float64)
    return np.stack([np.interp(t, idx, x[:, c]) for c in range(x.shape[1])], axis=1)


def slice_sec(x: np.ndarray, start_sec: float = 0.0, end_sec: float | None = None, rate: int = WORK_RATE) -> np.ndarray:
    a = max(0, int(round(start_sec * rate)))
    b = len(x) if end_sec is None else min(len(x), int(round(end_sec * rate)))
    if b <= a:
        return np.zeros((16, x.shape[1]), dtype=np.float64)
    return x[a:b].copy()


def trim_silence(
    x: np.ndarray,
    rate: int = WORK_RATE,
    lead_thresh_db: float = -46.0,
    trail_thresh_db: float = -54.0,
    keep_lead_ms: float = 1.5,
    keep_trail_ms: float = 28.0,
    trim_lead: bool = True,
    trim_trail: bool = True,
) -> np.ndarray:
    if len(x) < 32:
        return x.copy()
    env = np.abs(x).max(axis=1)
    pk = float(env.max())
    if pk < 1e-7:
        return x.copy()
    start = 0
    end = len(x)
    if trim_lead:
        nz = np.nonzero(env > pk * db(lead_thresh_db))[0]
        if len(nz) > 0:
            start = max(0, int(nz[0]) - int(round(keep_lead_ms * 1e-3 * rate)))
    if trim_trail:
        nz = np.nonzero(env > pk * db(trail_thresh_db))[0]
        if len(nz) > 0:
            end = min(len(x), int(nz[-1]) + int(round(keep_trail_ms * 1e-3 * rate)))
    if end <= start + 16:
        return x.copy()
    return x[start:end].copy()


def fade(x: np.ndarray, rate: int = WORK_RATE, fade_in_ms: float = 2.0, fade_out_ms: float = 35.0) -> np.ndarray:
    out = x.copy()
    fi = min(len(out), max(0, int(round(fade_in_ms * 1e-3 * rate))))
    fo = min(len(out), max(0, int(round(fade_out_ms * 1e-3 * rate))))
    if fi > 1:
        w = 0.5 - 0.5 * np.cos(np.linspace(0.0, math.pi, fi))
        out[:fi] *= w[:, None]
    if fo > 1:
        w = 0.5 + 0.5 * np.cos(np.linspace(0.0, math.pi, fo))
        out[-fo:] *= w[:, None]
    return out


def exp_decay(x: np.ndarray, tau_s: float, rate: int = WORK_RATE, hold_s: float = 0.03) -> np.ndarray:
    """Apply natural acoustic exponential decay after `hold_s` so tonal tails fade smoothly."""
    if tau_s <= 0 or len(x) == 0:
        return x.copy()
    t = np.arange(len(x), dtype=np.float64) / float(rate)
    env = np.where(t <= hold_s, 1.0, np.exp(-(t - hold_s) / tau_s))
    return x * env[:, None]


def _fft_filter(x: np.ndarray, rate: int, gain_fn) -> np.ndarray:
    n = len(x)
    if n < 8:
        return x.copy()
    freqs = np.fft.rfftfreq(n, d=1.0 / rate)
    H = gain_fn(freqs)
    out = np.empty_like(x)
    for c in range(x.shape[1]):
        out[:, c] = np.fft.irfft(np.fft.rfft(x[:, c]) * H, n=n)
    return out


def highpass(x: np.ndarray, fc_hz: float, rate: int = WORK_RATE) -> np.ndarray:
    if fc_hz <= 0:
        return x.copy()
    return _fft_filter(x, rate, lambda f: np.where(f < 1e-6, 0.0, 1.0 / np.sqrt(1.0 + (fc_hz / np.maximum(f, 1e-6)) ** 4)))


def lowpass(x: np.ndarray, fc_hz: float, rate: int = WORK_RATE) -> np.ndarray:
    if fc_hz <= 0 or fc_hz >= rate * 0.49:
        return x.copy()
    return _fft_filter(x, rate, lambda f: 1.0 / np.sqrt(1.0 + (f / fc_hz) ** 4))


def peaking_eq(x: np.ndarray, fc_hz: float, q: float, gain_db: float, rate: int = WORK_RATE) -> np.ndarray:
    if abs(gain_db) < 1e-3 or fc_hz <= 0:
        return x.copy()
    a = db(gain_db)
    bw = max(fc_hz / max(q, 0.2), 20.0)
    def g(f):
        bell = np.exp(-0.5 * ((f - fc_hz) / (bw * 0.5)) ** 2)
        return 1.0 + (a - 1.0) * bell
    return _fft_filter(x, rate, g)


def high_shelf(x: np.ndarray, fc_hz: float, gain_db: float, rate: int = WORK_RATE) -> np.ndarray:
    if abs(gain_db) < 1e-3 or fc_hz <= 0:
        return x.copy()
    a = db(gain_db)
    def g(f):
        t = 1.0 / (1.0 + (fc_hz / np.maximum(f, 1e-6)) ** 3)
        return 1.0 + (a - 1.0) * t
    return _fft_filter(x, rate, g)


def stereo_width(x: np.ndarray, width: float = 1.0) -> np.ndarray:
    if abs(width - 1.0) < 1e-3 or x.shape[1] != 2:
        return x.copy()
    mid = 0.5 * (x[:, 0] + x[:, 1])
    side = 0.5 * (x[:, 0] - x[:, 1]) * width
    return np.stack([mid + side, mid - side], axis=1)


def pan_stereo(x: np.ndarray, pan: float = 0.0) -> np.ndarray:
    """Equal-power pan in [-1, 1]."""
    if abs(pan) < 1e-3 or x.shape[1] != 2:
        return x.copy()
    pan = max(-1.0, min(1.0, pan))
    ang = (pan + 1.0) * (math.pi / 4.0)
    out = x.copy()
    out[:, 0] *= math.cos(ang) * math.sqrt(2.0)
    out[:, 1] *= math.sin(ang) * math.sqrt(2.0)
    return out


def soft_reverb(x: np.ndarray, rate: int = WORK_RATE, wet: float = 0.16, decay_s: float = 0.45, damp_hz: float = 4800.0) -> np.ndarray:
    """Clean, lush multi-tap stereo air reverb suitable for fantasy/modern UI cues."""
    if wet <= 1e-4 or len(x) < 16:
        return x.copy()
    tail_n = int(round(max(decay_s * 1.8, 0.25) * rate))
    buf = np.zeros((len(x) + tail_n, 2), dtype=np.float64)
    buf[: len(x)] = x
    # Prime-spaced early + diffuse taps with gentle stereo decorrelation
    taps_l = [0.013, 0.023, 0.037, 0.053, 0.079, 0.109, 0.149, 0.197, 0.257, 0.331]
    taps_r = [0.017, 0.029, 0.041, 0.061, 0.083, 0.113, 0.157, 0.211, 0.271, 0.349]
    wet_buf = np.zeros_like(buf)
    tau = max(decay_s / 3.0, 0.06)
    for c, taps in enumerate((taps_l, taps_r)):
        src = x[:, c]
        for idx, dt in enumerate(taps):
            off = int(round(dt * rate))
            if off >= len(wet_buf):
                continue
            g = math.exp(-dt / tau) * (1.0 if (idx % 2 == 0) else -0.88)
            take = min(len(src), len(wet_buf) - off)
            wet_buf[off : off + take, c] += src[:take] * g
    # Normalize wet impulse energy roughly to dry
    wet_buf = lowpass(highpass(wet_buf, 140.0, rate), damp_hz, rate)
    wet_norm = math.sqrt(sum(math.exp(-2.0 * dt / tau) for dt in taps_l))
    if wet_norm > 1e-6:
        wet_buf /= wet_norm
    return buf + wet_buf * wet


def soft_limit(x: np.ndarray, ceiling: float = 0.96) -> np.ndarray:
    pk = float(np.abs(x).max())
    if pk <= ceiling:
        return x
    knee = ceiling * 0.85
    mag = np.abs(x)
    over = np.maximum(0.0, mag - knee)
    scale = (ceiling - knee) * np.tanh(over / max(ceiling - knee, 1e-6))
    return np.where(mag > knee, np.sign(x) * (knee + scale), x)


def encode_ulaw_stereo(x32: np.ndarray) -> bytes:
    flat = np.clip(x32.reshape(-1), -1.0, 1.0)
    neg = flat < 0.0
    mag = np.log1p(MU * np.abs(flat)) / LOG1P_MU
    q = np.clip(np.round(mag * 127.0), 0, 127).astype(np.uint8)
    return (q | (neg.astype(np.uint8) << 7)).tobytes()


_ULAW_LUT = np.array(
    [
        (-((math.exp(((b & 0x7F) / 127.0) * LOG1P_MU) - 1.0) / MU)
         if (b & 0x80)
         else ((math.exp(((b & 0x7F) / 127.0) * LOG1P_MU) - 1.0) / MU))
        for b in range(256)
    ],
    dtype=np.float32,
)


def decode_ulaw_stereo(data: bytes) -> np.ndarray:
    arr = np.frombuffer(data, dtype=np.uint8)
    return _ULAW_LUT[arr].reshape(-1, 2).astype(np.float64)


def infer_tier(name: str) -> str:
    s = name.lower()
    if any(k in s for k in ("hover", "nav", "focus", "tick")):
        return "hover"
    if any(k in s for k in ("step", "up", "down", "limit", "scroll", "deal", "slider", "layer")):
        return "step"
    if any(k in s for k in ("page", "tab", "switch", "hero", "open", "close", "flip", "preset")):
        return "tab"
    if any(k in s for k in ("toggle", "fav", "ban", "mute", "check", "cloth", "equip", "unequip", "outfit", "accessory")):
        return "toggle"
    if any(k in s for k in ("upgrade", "pull", "rank", "depart", "major", "reset", "reveal", "ceremony", "legend", "gold", "rare")):
        return "ceremony"
    if any(k in s for k in ("confirm", "cancel", "save", "load", "light", "refund", "sell", "sigil", "send", "click")):
        return "confirm"
    return "confirm"


def analyze_audio(x: np.ndarray, rate: int = WORK_RATE, tier: str | None = None, name: str = "") -> dict[str, Any]:
    """Compute objective UI SFX quality metrics and PASS/WARN/FAIL verdict."""
    if x.ndim == 1:
        x = np.repeat(x[:, None], 2, axis=1)
    n = len(x)
    dur_s = n / float(rate)
    mono = 0.5 * (x[:, 0] + x[:, 1])
    env = np.abs(x).max(axis=1)
    peak = float(env.max()) if n else 0.0
    rms = float(np.sqrt(np.mean(x * x))) if n else 0.0
    dc = float(np.max(np.abs(np.mean(x, axis=0)))) if n else 0.0
    clip_samples = int(np.sum(np.abs(x) >= 0.995))

    onset_ms = 0.0
    if peak > 1e-6:
        nz = np.nonzero(env >= peak * db(-32.0))[0]
        if len(nz) > 0:
            onset_ms = float(nz[0]) * 1000.0 / rate

    # Start/end pop discontinuity check
    start_jump = float(env[: max(1, int(0.0005 * rate))].max()) if n else 0.0
    end_jump = float(env[-max(1, int(0.001 * rate)) :].max()) if n else 0.0

    # Spectral profile
    mag_spec = np.abs(np.fft.rfft(mono))
    spec = mag_spec ** 2
    freqs = np.fft.rfftfreq(n, d=1.0 / rate)
    tot_e = float(np.sum(spec)) + 1e-18

    def band_share(lo: float, hi: float) -> float:
        m = (freqs >= lo) & (freqs < hi)
        return float(np.sum(spec[m]) / tot_e)

    bands = {
        "sub_lt120": round(band_share(0.0, 120.0), 3),
        "low_120_500": round(band_share(120.0, 500.0), 3),
        "mid_500_2500": round(band_share(500.0, 2500.0), 3),
        "harsh_2500_6500": round(band_share(2500.0, 6500.0), 3),
        "air_6500_14000": round(band_share(6500.0, 14000.0), 3),
    }
    centroid_hz = float(np.sum(freqs * spec) / tot_e)

    # Narrowband tonal energy share in 1–6.5 kHz (single 50 Hz bin vs total signal energy)
    # Accurately catches piercing glass/bell pure-tone resonances without false positives on warm low-passed cues.
    m_tonal = (freqs >= 1000.0) & (freqs <= 6500.0)
    if np.any(m_tonal):
        sub_p = spec[m_tonal]
        tonal_hz = float(freqs[m_tonal][int(np.argmax(sub_p))])
        m_narrow = (freqs >= tonal_hz - 25.0) & (freqs <= tonal_hz + 25.0)
        tonal_narrow = float(np.sum(spec[m_narrow]) / tot_e)
    else:
        tonal_narrow = 0.0
        tonal_hz = 0.0

    # Compact 24-bin waveform envelope for audition HTML sparklines
    bins = 24
    if n >= bins:
        trimmed = env[: (n // bins) * bins].reshape(bins, -1).max(axis=1)
        spark = [int(round(v / max(peak, 1e-9) * 100)) for v in trimmed]
    else:
        spark = [0] * bins

    used_tier = tier or infer_tier(name)
    spec_tier = TIERS.get(used_tier, TIERS["confirm"])
    warns: list[str] = []
    fails: list[str] = []

    if peak < 1e-4:
        fails.append("silent_audio")
    if clip_samples > 0:
        fails.append(f"clipping({clip_samples})")
    if dc > 0.02:
        warns.append(f"dc_offset({dc:.3f})")
    if peak > 0.05 and start_jump > peak * 0.45 and onset_ms < 0.3:
        warns.append("hard_start_pop")
    if peak > 0.05 and end_jump > max(0.03, peak * 0.12):
        warns.append("untrimmed_end_pop")
    if onset_ms > spec_tier["onset_max_ms"]:
        (fails if onset_ms > spec_tier["onset_max_ms"] * 2.5 else warns).append(
            f"late_onset({onset_ms:.1f}ms>{spec_tier['onset_max_ms']:.0f}ms)"
        )
    if dur_s > spec_tier["dur_max"]:
        warns.append(f"too_long({dur_s:.2f}s>{spec_tier['dur_max']:.2f}s)")
    if peak < spec_tier["peak_min"] and to_dbfs(rms) < spec_tier["rms_max_dbfs"] - 5.0:
        warns.append(f"too_quiet(peak={peak:.2f}<{spec_tier['peak_min']:.2f})")
    if peak > spec_tier["peak_max"]:
        warns.append(f"too_loud(peak={peak:.2f}>{spec_tier['peak_max']:.2f})")
    if to_dbfs(rms) > spec_tier["rms_max_dbfs"]:
        warns.append(f"sustained_loud(rms={to_dbfs(rms):.1f}>{spec_tier['rms_max_dbfs']:.1f}dBFS)")
    if bands["harsh_2500_6500"] > spec_tier["harsh_max"]:
        warns.append(f"harsh_upper_mid({bands['harsh_2500_6500']*100:.0f}%)")
    if bands["harsh_2500_6500"] + bands["air_6500_14000"] > 0.72 and centroid_hz > 5200:
        warns.append(f"bright_piercing(centroid={centroid_hz:.0f}Hz)")
    if dur_s >= 0.35 and tonal_narrow > spec_tier["tonal_narrow_max"]:
        warns.append(f"piercing_tonal_ring({tonal_narrow*100:.0f}%@{tonal_hz:.0f}Hz)")

    status = "FAIL" if fails else ("WARN" if warns else "PASS")
    return {
        "name": name,
        "tier": used_tier,
        "status": status,
        "duration_s": round(dur_s, 3),
        "onset_ms": round(onset_ms, 1),
        "peak": round(peak, 3),
        "peak_dbfs": round(to_dbfs(peak), 1),
        "rms_dbfs": round(to_dbfs(rms), 1),
        "crest_db": round(to_dbfs(peak) - to_dbfs(rms), 1) if rms > 1e-9 else 0.0,
        "centroid_hz": round(centroid_hz, 0),
        "tonal_narrow_pct": round(tonal_narrow * 100.0, 1),
        "tonal_hz": round(tonal_hz, 0),
        "bands": bands,
        "clip_samples": clip_samples,
        "fails": fails,
        "warns": warns,
        "spark": spark,
    }
