"""Deterministic audio material synthesis for the MM-T03 golden fixture corpus.

Reproducibility contract
-----------------------
- All material is synthesized from fixed seeds via numpy's `default_rng`
  (PCG64 — bit-stream stable across numpy versions by NumPy policy).
- Signals are float64 in [-1, 1) then quantized to 16-bit PCM via `wave`
  (stdlib) — no platform-dependent rounding.
- Same generator version + same pinned deps => byte-identical files.
  `verify_golden.py --regen-check` re-runs this module and diffs sha256.

All dB conventions are dBFS full-scale (1.0 == 0 dBFS).
"""
from __future__ import annotations

import math
import wave

import numpy as np

SR = 48000  # every fixture is 48 kHz


def white(seed: int, n: int) -> np.ndarray:
    """Deterministic white noise, unit RMS-ish (std=1), float64."""
    rng = np.random.default_rng(seed)
    return rng.standard_normal(n)


def pink(seed: int, n: int) -> np.ndarray:
    """Pink (1/f) noise via Voss-McCartney octave superposition — bounded by
    construction (no resonant IIR), fully deterministic from the seed.
    Normalized to RMS = 1/sqrt(3)."""
    rng = np.random.default_rng(seed)
    acc = np.zeros(n)
    o = 0
    while (1 << o) < n:
        step = 1 << o
        k = rng.standard_normal(n // step + 1)
        acc += k[np.arange(n) // step]
        o += 1
    rms = np.sqrt(np.mean(acc * acc))
    return acc * (0.5773502691896258 / rms)  # RMS -> 1/sqrt(3)


def sine(freq: float, n: int, amp: float, sr: int = SR) -> np.ndarray:
    """Coherent sine, zero phase, integer number of periods preferred by caller."""
    t = np.arange(n) / sr
    return amp * np.sin(2.0 * math.pi * freq * t)


def square(freq: float, n: int, amp: float, sr: int = SR) -> np.ndarray:
    """Unit square wave, no DC (half-period symmetry), +amp for first half period."""
    period = sr / freq  # 48.0 for 1 kHz @ 48 kHz — exact
    phase = np.remainder(np.arange(n), int(period) * 2)
    return np.where(phase < int(period), amp, -amp)


def chord(seed: int, n: int, sr: int = SR) -> np.ndarray:
    """Deterministic harmonic-tone 'program bed' (110/220/330/550/1100 Hz mix
    with 1/k rolloff and seed-picked phase in multiples of pi/4)."""
    rng = np.random.default_rng(seed)
    t = np.arange(n) / sr
    out = np.zeros(n)
    for k, f in enumerate((110.0, 220.0, 330.0, 550.0, 1100.0)):
        phi = (int(rng.integers(0, 8)) * math.pi) / 4.0
        out += (1.0 / (k + 1)) * np.sin(2.0 * math.pi * f * t + phi)
    rms = np.sqrt(np.mean(out * out))
    return out / rms  # RMS -> 1.0 before gain targeting


def norm_peak(x: np.ndarray, ceiling: float = 0.9) -> np.ndarray:
    """Scale to a peak ceiling (-1.06 dBFS) so unit-gain WAV bases never
    clip; keeps gain-targeting math exact."""
    p = float(np.max(np.abs(x)))
    return x * (ceiling / p) if p > ceiling else x


def dbfs_db(x_db: float) -> float:
    return 10.0 ** (x_db / 20.0)


def gain_db(x: np.ndarray, g_db: float) -> np.ndarray:
    return x * (10.0 ** (g_db / 20.0))


def to_stereo(x: np.ndarray) -> np.ndarray:
    """Duplicate mono to L=R (correlated stereo)."""
    return np.column_stack((x, x))


def write_wav_int16(path, data: np.ndarray, sr: int = SR) -> None:
    """Write (n,) mono or (n,2) stereo float [-1,1) as 16-bit PCM."""
    if data.ndim == 1:
        data = data[:, None]
    # Symmetric quantization, clip inside int16 range.
    q = np.clip(np.rint(data * 32768.0) - (data >= 0), -32768, 32767)
    q = np.rint(q).astype(np.int16)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(data.shape[1])
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(q.tobytes(order="C"))
