"""Oracle measurement runners for the golden fixture corpus.

Measurement truth = ffmpeg `ebur128` filter (EBU R 128 / ITU-R BS.1770-4).
Cross-check      = pyloudnorm (integrated, LRA, ST series) + scipy 4x
                   oversampled true peak (pyloudnorm 0.2.0 has no TP helper).
Band spot-check  = scipy zero-phase 2nd-order Butterworth (4th-order
                   effective slope), edges per OQ-08 (settings defaults).

Every runner shells out through subprocess with explicit argument lists;
no shell interpolation, no ambient config reads.
"""
from __future__ import annotations

import hashlib
import re
import subprocess
from pathlib import Path

import numpy as np

FFMPEG = "ffmpeg"
FFPROBE = "ffprobe"

# OQ-08 default band edges (Hz): Sub 20-60, Bass 60-250, Low-mid 250-2k,
# High-mid 2k-6k, High 6k-20k.
BAND_EDGES = [(20.0, 60.0), (60.0, 250.0), (250.0, 2000.0),
              (2000.0, 6000.0), (6000.0, 20000.0)]
BAND_NAMES = ["sub", "bass", "low_mid", "high_mid", "high"]


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def load_pinned_juce_pcm(path: Path, channels: int) -> np.ndarray:
    """Load a corpus-pinned pinned-JUCE decode PCM artifact
    (zlib-compressed little-endian float32, interleaved -> (n, channels)).

    OQ-32 option (a) lane: for fixtures whose band anchors are re-anchored
    to the pinned-JUCE decode (the codec the analyzer links, JUCE 9.0.4),
    the decoded PCM itself is recorded as a corpus artifact under
    fixtures/expected/juce/ so verification is reproducible without a JUCE
    toolchain in the oracle harness. Integrity is the sha256 recorded in
    golden.json band_anchor_provenance."""
    import zlib
    raw = zlib.decompress(Path(path).read_bytes())
    return np.frombuffer(raw, dtype="<f4").reshape(-1, channels)


def ffprobe_info(path: Path) -> dict:
    """container/codec/sample-rate/channels/duration."""
    r = subprocess.run(
        [FFPROBE, "-hide_banner", "-v", "error", "-print_format", "json",
         "-show_streams", "-show_format", str(path)],
        capture_output=True, text=True, check=True)
    import json
    info = json.loads(r.stdout)
    st = next(s for s in info["streams"] if s.get("codec_type") == "audio")
    return {
        "codec": st["codec_name"],
        "sample_rate": int(st["sample_rate"]),
        "channels": int(st["channels"]),
        "duration_s": float(info["format"]["duration"]),
    }


def decode_samples(path: Path) -> tuple[np.ndarray, int]:
    """Decode any supported container to float64 (n, channels) via ffmpeg."""
    info = ffprobe_info(path)
    r = subprocess.run(
        [FFMPEG, "-hide_banner", "-v", "error", "-i", str(path),
         "-f", "f64le", "-acodec", "pcm_f64le", "-"],
        capture_output=True, check=True)
    flat = np.frombuffer(r.stdout, dtype="<f8")
    ch = info["channels"]
    n = flat.size // ch
    return flat[: n * ch].reshape(n, ch), info["sample_rate"]


def ffmpeg_ebur128(path: Path) -> dict:
    """Integrated, LRA (EBU Tech 3341), true peak, and per-100 ms
    short-term series from one ffmpeg ebur128 pass (metadata=1)."""
    r = subprocess.run(
        [FFMPEG, "-hide_banner", "-nostats", "-i", str(path),
         "-filter_complex", "ebur128=metadata=1:peak=true,ametadata=mode=print",
         "-f", "null", "-"],
        capture_output=True, text=True, check=True)
    err = r.stderr
    lines = err.split("summary:")[-1].splitlines()

    def _num(section: str, label: str) -> float:
        # ffmpeg summary sections: label line at indent N, entries deeper.
        start = None
        for i, l in enumerate(lines):
            if l.strip() == f"{section}:":
                start = i
                break
        if start is None:
            raise RuntimeError(f"ebur128 summary: section {section!r} missing")
        ind = len(lines[start]) - len(lines[start].lstrip())
        for l in lines[start + 1:]:
            if not l.strip():
                continue
            i2 = len(l) - len(l.lstrip())
            if i2 <= ind:
                break
            m = re.search(rf"{label}:\s*(-?[\d.]+)\s*(?:LUFS|dBFS|LU)", l)
            if m:
                return float(m.group(1))
        raise RuntimeError(f"ebur128 summary: no {label!r} in {section!r}")

    # Short-term series from frame metadata (one block per 100 ms).
    s_vals: list[float] = []
    for m in re.finditer(r"lavfi\.r128\.S=(-?[\d.]+)", err):
        s_vals.append(float(m.group(1)))
    if not s_vals:
        raise RuntimeError("ebur128: no per-frame S metadata parsed")

    return {
        "integrated_lufs": _num("Integrated loudness", "I"),
        "integrated_threshold_lufs": _num("Integrated loudness", "Threshold"),
        "lra_lu": _num("Loudness range", "LRA"),
        "lra_low_lufs": _num("Loudness range", "LRA low"),
        "lra_high_lufs": _num("Loudness range", "LRA high"),
        "lra_threshold_lufs": _num("Loudness range", "Threshold"),
        "true_peak_dbtp": _num("True peak", "Peak"),
        "st_frame_count": len(s_vals),
        "st_values": s_vals,
    }


def st_series_pyloudnorm(data: np.ndarray, sr: int) -> np.ndarray:
    """Short-term loudness (3.0 s window, 100 ms hop) via pyloudnorm
    blockwise metering."""
    import pyloudnorm
    meter = pyloudnorm.Meter(sr)
    # blockwise_loudness accepts (n,) or (n,2); BS.1770 channel summation is
    # internal (sum of K-weighted mean-squares, same as ffmpeg/libebur128).
    return np.asarray(meter.blockwise_loudness(data, block_size=3.0,
                                               overlap=2.9))


def true_peak_scipy(data: np.ndarray, sr: int) -> float:
    """BS.1770-4-style 4x oversampled true peak via resample_poly."""
    from scipy.signal import resample_poly
    up = 4
    peak = 0.0
    for c in range(data.shape[1]):
        over = resample_poly(data[:, c], up, 1)
        peak = max(peak, float(np.max(np.abs(over))))
    return 20.0 * np.log10(peak) if peak > 0 else -200.0


def bands_scipy(data: np.ndarray, sr: int) -> dict[str, float]:
    """5-band level in dBFS: zero-phase (filtfilt) 2nd-order Butterworth
    bandpass per band (4th-order effective), per-channel band power averaged
    over channels, 10log10(mean power)."""
    from scipy.signal import butter, sosfiltfilt
    nyq = sr / 2.0
    out: dict[str, float] = {}
    for (lo, hi), name in zip(BAND_EDGES, BAND_NAMES):
        sos = butter(2, [lo / nyq, min(hi, 0.95 * nyq) / nyq], btype="bandpass",
                     output="sos")
        total = 0.0
        for c in range(data.shape[1]):
            b = sosfiltfilt(sos, data[:, c])
            total += float(np.mean(b * b))
        p = total / data.shape[1]
        out[name] = 10.0 * np.log10(p) if p > 0 else -200.0
    return out


def pyloudnorm_metrics(path: Path) -> dict:
    """Cross-check metrics for one fixture."""
    import pyloudnorm
    data, sr = decode_samples(path)
    meter = pyloudnorm.Meter(sr)
    mono = data if data.shape[1] > 1 else data[:, 0]
    return {
        "integrated_lufs": round(meter.integrated_loudness(mono), 4),
        "lra_lu": round(meter.loudness_range(mono), 4),
        "true_peak_dbtp": round(true_peak_scipy(data, sr), 4),
    }


def encode_mp3(src_wav: Path, dst_mp3: Path, bitrate: str = "192k") -> None:
    subprocess.run(
        [FFMPEG, "-hide_banner", "-v", "error", "-y", "-i", str(src_wav),
         "-codec:a", "libmp3lame", "-b:a", bitrate, str(dst_mp3)],
        check=True)


def tool_versions() -> dict:
    v = subprocess.run([FFMPEG, "-hide_banner", "-version"],
                       capture_output=True, text=True).stdout.splitlines()[0]
    import pyloudnorm, scipy, numpy
    return {
        "ffmpeg": v,
        "numpy": numpy.__version__,
        "scipy": scipy.__version__,
        "pyloudnorm": "0.2.0",
    }
