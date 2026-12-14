#!/usr/bin/env python3
"""Reproducible generator for the MM-T03 golden fixture corpus.

Usage:
    python tools/oracle/generate_fixtures.py [--out fixtures]

Writes every WAV in `catalog.py` (48 kHz, 16-bit PCM) and every MP3 via
ffmpeg libmp3lame (192k CBR). Loudness-targeted material is two-pass:
measure the unit-gain base with the ffmpeg oracle, apply the exact linear
gain, re-quantize — linear-in-dB so the target holds within quantization
noise (~0.05 LU). Deterministic end-to-end: fixed seeds, no clock, no
ambient config; `verify_golden.py --regen-check` byte-diffs a regeneration.
"""
from __future__ import annotations

import argparse
import sys
import tempfile
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import catalog  # noqa: E402
import oracle  # noqa: E402
import synth  # noqa: E402

SR = synth.SR


def n_s(dur: float) -> int:
    return int(round(dur * SR))


def measured_integrated(path: Path) -> float:
    return oracle.ffmpeg_ebur128(path)["integrated_lufs"]


def write_targeted(out_root: Path, spec: dict, scratch: Path,
                   material: np.ndarray, target: float, tag: str) -> None:
    """Two-pass gain targeting: measure unit base, shift exactly to target."""
    base = scratch / f"base_{tag}.wav"
    synth.write_wav_int16(base, material)
    i0 = measured_integrated(base)
    final = synth.gain_db(material, target - i0)
    dest = out_root / spec["path"]
    dest.parent.mkdir(parents=True, exist_ok=True)
    synth.write_wav_int16(dest, final)
    print(f"  {spec['path']}: base I={i0:+.2f} -> gain {target - i0:+.2f} dB")


def build_material(spec: dict, scratch: Path, tag: str) -> np.ndarray:
    """Return (n, ch) float material at unit/known gain, gain NOT targeted
    (targeting happens in write_targeted / section-wise below)."""
    kind = spec["kind"]
    if kind == "sine":
        x = synth.sine(spec["freq"], n_s(spec["dur"]),
                       synth.dbfs_db(spec["amp_db"]))
        return synth.to_stereo(x) if spec["ch"] == 2 else x
    if kind == "square":
        x = synth.square(spec["freq"], n_s(spec["dur"]),
                         synth.dbfs_db(spec["amp_db"]))
        return synth.to_stereo(x) if spec["ch"] == 2 else x
    if kind in ("pink", "chord"):
        x = (synth.pink(spec["seed"], n_s(spec["dur"]))
             if kind == "pink" else synth.chord(spec["seed"], n_s(spec["dur"])))
        x = synth.norm_peak(x)
        return synth.to_stereo(x) if spec["ch"] == 2 else x
    if kind == "gated3":
        # Section-wise targeted 3-part program. Bases are measured in the
        # final channel config (BS.1770 sums channels; mono-base targets would
        # land 3.01 LU under the stereo fixture).
        parts = []
        for si, sec in enumerate(spec["sections"]):
            x = synth.norm_peak(synth.pink(spec["seed"] + 11 * si,
                                           n_s(sec["dur"])))
            base = scratch / f"base_{tag}_sec{si}.wav"
            synth.write_wav_int16(base, synth.to_stereo(x))
            i0 = measured_integrated(base)
            parts.append(synth.gain_db(x, sec["target_lufs"] - i0))
        return synth.to_stereo(np.concatenate(parts))
    if kind == "gated2":
        half = n_s(spec["dur"]) // 2
        parts = []
        for si in (0, 1):
            x = synth.norm_peak(synth.pink(spec["seed"] + 11 * si, half))
            base = scratch / f"base_{tag}_sec{si}.wav"
            synth.write_wav_int16(base, synth.to_stereo(x))
            i0 = measured_integrated(base)
            parts.append(synth.gain_db(x, spec["target_lufs"] - i0 +
                                       (0.0 if si == 0 else -8.0)))
        return synth.to_stereo(np.concatenate(parts))
    if kind == "burst":
        bed = synth.norm_peak(synth.pink(spec["seed"], n_s(spec["dur"])))
        base = scratch / f"base_{tag}_bed.wav"
        synth.write_wav_int16(base, synth.to_stereo(bed))
        i0 = measured_integrated(base)
        bed_g = synth.gain_db(bed, spec["target_lufs"] - i0)
        burst_w = synth.norm_peak(synth.white(spec["seed"] + 7, n_s(1.0)))
        bb = scratch / f"base_{tag}_burst.wav"
        synth.write_wav_int16(bb, synth.to_stereo(burst_w))
        bi0 = measured_integrated(bb)
        for b in spec["bursts"]:
            g = synth.gain_db(synth.norm_peak(
                synth.white(spec["seed"] + 7, n_s(b["dur"]))),
                b["target_lufs"] - bi0)
            s0 = int(b["start"] * SR)
            bed_g[s0: s0 + n_s(b["dur"])] += g
        return synth.to_stereo(bed_g)
    raise ValueError(f"unknown kind {kind!r}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=str(
        Path(__file__).resolve().parents[2] / "fixtures"))
    args = ap.parse_args()
    out_root = Path(args.out).resolve()
    out_root.mkdir(parents=True, exist_ok=True)

    with tempfile.TemporaryDirectory(prefix="mm-fixtures-src-") as td:
        scratch = Path(td)

        print("WAV fixtures:")
        for spec in catalog.ALL:
            kind = spec["kind"]
            if kind in ("mp3_from", "mp3_scratch", "mp3_padded"):
                continue
            dest = out_root / spec["path"]
            if kind == "sine" or kind == "square":
                dest.parent.mkdir(parents=True, exist_ok=True)
                synth.write_wav_int16(
                    dest, build_material(spec, scratch, spec["id"]))
                print(f"  {spec['path']} ({kind}, no gain targeting)")
            elif kind in ("gated3", "burst"):
                # Targeting already done section-wise in build_material.
                dest.parent.mkdir(parents=True, exist_ok=True)
                synth.write_wav_int16(
                    dest, build_material(spec, scratch, spec["id"]))
                print(f"  {spec['path']} ({kind}, internal targeting)")
            else:
                write_targeted(out_root, spec, scratch,
                               build_material(spec, scratch, spec["id"]),
                               spec["target_lufs"], spec["id"])

        print("MP3 fixtures (ffmpeg libmp3lame 192k CBR):")
        wav_by_id = {s["id"]: out_root / s["path"] for s in catalog.ALL
                     if not s["path"].endswith(".mp3")}
        for spec in catalog.ALL:
            if not spec["path"].endswith(".mp3"):
                continue
            dest = out_root / spec["path"]
            dest.parent.mkdir(parents=True, exist_ok=True)
            if spec["kind"] == "mp3_from":
                oracle.encode_mp3(wav_by_id[spec["source"]], dest)
            elif spec["kind"] == "mp3_scratch":
                tmp = scratch / f"src_{spec['id']}.wav"
                ms = dict(spec)
                ms["kind"] = spec["mat"]
                mat = build_material(ms, scratch, spec["id"])
                synth.write_wav_int16(tmp, mat)
                i0 = measured_integrated(tmp)
                synth.write_wav_int16(tmp, synth.gain_db(mat,
                                                         spec["target_lufs"] - i0))
                oracle.encode_mp3(tmp, dest)
            elif spec["kind"] == "mp3_padded":
                src = wav_by_id[spec["source"]]
                data, sr = oracle.decode_samples(src)
                pad = np.zeros((int(round(spec["pad_s"] * sr)), data.shape[1]))
                tmp = scratch / f"src_{spec['id']}.wav"
                synth.write_wav_int16(tmp, np.concatenate((data, pad)))
                oracle.encode_mp3(tmp, dest)
            print(f"  {spec['path']}")

    print(f"OK: corpus written under {out_root}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
