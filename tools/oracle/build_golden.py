#!/usr/bin/env python3
"""Build fixtures/expected/golden.json + tolerances.json from the corpus.

Measurement truth = ffmpeg ebur128 (EBU R 128 / BS.1770-4). pyloudnorm +
scipy 4x-TP recorded as cross-check; scipy zero-phase Butterworth bands
recorded as the MM-T06 band spot-check oracle. Physics invariants from
catalog.py are evaluated here — a failing invariant blocks corpus creation.

Run order: generate_fixtures.py -> build_golden.py -> verify_golden.py
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from datetime import datetime, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import catalog  # noqa: E402
import oracle  # noqa: E402


def measure_fixture(root: Path, spec: dict) -> dict:
    path = root / spec["path"]
    info = oracle.ffprobe_info(path)
    data, sr = oracle.decode_samples(path)
    ebr = oracle.ffmpeg_ebur128(path)
    pln = oracle.pyloudnorm_metrics(path)
    bands = oracle.bands_scipy(data, sr)

    anchors = []
    for a in spec.get("anchors", []):
        idx = round(a["t_s"] / 0.1)
        val = ebr["st_values"][idx]
        anchors.append(dict(name=a["name"], t_s=a["t_s"], st_index=idx,
                            short_term_lufs=round(val, 3)))

    n = data.shape[0]
    dur = n / sr
    st_len = math.ceil((dur - 3.0) / 0.1) + 1 if dur > 3.0 else 0

    return dict(
        path=spec["path"],
        sha256=oracle.sha256(path),
        format=info["codec"],
        sample_rate=sr,
        channels=info["channels"],
        decoded_sample_count=n,
        duration_s=round(dur, 6),
        expected_st_len_engine=st_len,
        golden=dict(  # ffmpeg ebur128 — THE reference
            integrated_lufs=ebr["integrated_lufs"],
            integrated_threshold_lufs=ebr["integrated_threshold_lufs"],
            lra_lu=ebr["lra_lu"],
            lra_low_lufs=ebr["lra_low_lufs"],
            lra_high_lufs=ebr["lra_high_lufs"],
            true_peak_dbtp=ebr["true_peak_dbtp"],
            st_anchors=anchors,
        ),
        cross_check=dict(  # pyloudnorm integrated/LRA + scipy 4x TP
            integrated_lufs=pln["integrated_lufs"],
            lra_lu=pln["lra_lu"],
            true_peak_dbtp=pln["true_peak_dbtp"],
        ),
        bands_scipy_dbfs={k: round(float(v), 3) for k, v in bands.items()},
        design=spec.get("design", {}),
        covers_acs=spec.get("covers", []),
    )


def eval_invariants(fx: dict[str, dict]) -> list[dict]:
    out = []
    for inv in catalog.INVARIANTS:
        # hand-rolled per-rule evaluation (explicit, no eval of prose)
        ok = True
        detail = ""
        if inv["id"] == "square_tp_overshoot":
            tp = fx[inv["fixture"]]["golden"]["true_peak_dbtp"]
            ok = tp >= 0.1
            detail = f"TP={tp:+.2f} dBTP"
        elif inv["id"] == "k_shelf_10k_vs_1k":
            a = fx["sine10k_stereo"]["golden"]["integrated_lufs"]
            b = fx["sine1k_mono"]["golden"]["integrated_lufs"]
            ok = a - b >= 3.0
            detail = f"10k I={a:.2f} - 1k I={b:.2f} = {a - b:+.2f} LU"
        elif inv["id"] in ("sub_dominance_40hz", "high_dominance_10k"):
            b = fx[inv["fixture"]]["bands_scipy_dbfs"]
            if inv["id"] == "sub_dominance_40hz":
                top = b["sub"]
                rest = max(b["bass"], b["low_mid"], b["high_mid"], b["high"])
            else:
                top = b["high"]
                rest = max(b["sub"], b["bass"], b["low_mid"], b["high_mid"])
            ok = top - rest >= 20.0
            detail = f"dominant {top:.2f} vs next {rest:.2f} = {top - rest:.2f} dB"
        out.append(dict(id=inv["id"], passes=bool(ok), detail=detail,
                        cites=inv["cites"]))
    return out


def apply_pinned_juce_anchors(root: Path, entry: dict, spec: dict,
                              pinned: dict) -> dict:
    """OQ-32 option (a) (owner directive 2026-12-11): re-anchor declared
    bands to the pinned-JUCE decode artifact — the exact codec output the
    analyzer links (JUCE 9.0.4 mp3lib). Tolerances are NOT widened; the
    artifact itself is corpus-pinned and re-verifiable by verify_golden.
    Provenance is recorded on the fixture entry (band_anchor_provenance)."""
    art = root / "expected" / pinned["artifact"]
    if not art.exists():
        raise SystemExit(f"ABORT: pinned-JUCE artifact missing for "
                         f"{spec['id']}: {art}")
    if oracle.sha256(art) != pinned["artifact_sha256_zlib"]:
        raise SystemExit(f"ABORT: pinned-JUCE artifact sha256 mismatch for "
                         f"{spec['id']}")
    jp = oracle.load_pinned_juce_pcm(art, channels=entry["channels"])
    if jp.shape[0] != entry["decoded_sample_count"]:
        raise SystemExit(f"ABORT: pinned-JUCE artifact extent {jp.shape[0]} "
                         f"!= decoded_sample_count "
                         f"{entry['decoded_sample_count']} ({spec['id']})")
    jb = oracle.bands_scipy(jp, entry["sample_rate"])
    replaced = {}
    for k, v in pinned["bands"].items():
        raw = float(jb[k])
        if abs(round(raw, 3) - v) > 0.001:
            raise SystemExit(f"ABORT: pinned anchor drift {spec['id']} "
                             f"band {k}: artifact measures {raw:.3f} vs "
                             f"registry {v}")
        replaced[k] = dict(from_anchor=entry["bands_scipy_dbfs"][k],
                           to_anchor=v, pinned_juce_dbfs=round(raw, 6))
        entry["bands_scipy_dbfs"][k] = v
    entry["band_anchor_provenance"] = dict(
        ruling="OQ-32 option (a), owner directive 2026-12-11 (card "
               "t_3285a849): pinned-JUCE decode is band truth for unpaired "
               "lossy fixtures; analyzer side proven-closed (run-170 "
               "alignment probe)",
        toolchain=pinned["toolchain"],
        juce_zip_sha256=pinned["juce_zip_sha256"],
        decode=dict(codec_visible_frames=pinned["codec_visible_frames"],
                    oracle_extent_clamp=pinned["oracle_extent_clamp"],
                    lag_frames_vs_ffmpeg=pinned["lag_frames"]),
        artifact=dict(artifact_rel_path="expected/" + pinned["artifact"],
                      sha256_zlib=pinned["artifact_sha256_zlib"],
                      sha256_raw_pcm=pinned["artifact_sha256_raw"]),
        measurement=pinned["measurement"],
        replaced=replaced,
        unchanged_bands="bass/low_mid/high_mid remain ffmpeg-oracle anchors "
                        "(pinned-JUCE deltas 0.014/0.012/0.241 dB, inside "
                        "the 0.5 dB gate)",
        cites=pinned["cites"],
    )
    return entry


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--fixtures", default=str(
        Path(__file__).resolve().parents[2] / "fixtures"))
    args = ap.parse_args()
    root = Path(args.fixtures).resolve()

    fx: dict[str, dict] = {}
    for spec in catalog.ALL:
        print(f"measuring {spec['path']} ...")
        entry = measure_fixture(root, spec)
        pinned = catalog.PINNED_JUCE_BAND_ANCHORS.get(spec["id"])
        if pinned:
            entry = apply_pinned_juce_anchors(root, entry, spec, pinned)
        fx[spec["id"]] = entry

    album_ids = [s["id"] for s in catalog.ALBUM_TRACKS]
    ints = [fx[i]["golden"]["integrated_lufs"] for i in album_ids]
    tps_by = {i: fx[i]["golden"]["true_peak_dbtp"] for i in album_ids}
    mean = round(sum(ints) / len(ints), 2)
    album = dict(
        dir=catalog.ALBUM_DIR,
        track_ids=album_ids,
        derived=dict(  # AC-AM-020/-021 substrates: exact arithmetic on golden
            mean_integrated_lufs=mean,
            spread_lu=round(max(ints) - min(ints), 2),
            max_integrated_lufs=round(max(ints), 2),
            min_integrated_lufs=round(min(ints), 2),
        ),
        predicted_chips_oq10=dict(  # advisory, thresholds OQ-10 defaults
            loud=[fx[i]["path"] for i in album_ids
                  if fx[i]["golden"]["integrated_lufs"] >= mean + 1.5],
            quiet=[fx[i]["path"] for i in album_ids
                   if fx[i]["golden"]["integrated_lufs"] <= mean - 1.5],
            clip=[fx[i]["path"] for i in album_ids if tps_by[i] >= -0.3],
        ),
    )

    inv = eval_invariants(fx)
    failed = [i for i in inv if not i["passes"]]
    for i in inv:
        print(f"  invariant {i['id']}: {'PASS' if i['passes'] else 'FAIL'} "
              f"({i['detail']})")
    if failed:
        print("ABORT: corpus invariants failed — fix fixture design, "
              "never widen physics.", file=sys.stderr)
        return 1

    doc = dict(
        schema_version=1,
        generated_utc=datetime.now(timezone.utc).isoformat(timespec="seconds"),
        tool_versions=oracle.tool_versions(),
        tolerances=catalog.TOLERANCES,
        album=album,
        invariants=inv,
        fixtures=fx,
    )
    out = root / "expected" / "golden.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(doc, indent=2, sort_keys=True,
                              default=float) + "\n",
                   encoding="utf-8")
    tol = root / "expected" / "tolerances.json"
    tol.write_text(json.dumps(catalog.TOLERANCES, indent=2, sort_keys=True,
                              default=float) +
                   "\n", encoding="utf-8")
    print(f"wrote {out} ({len(fx)} fixtures) and {tol}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
