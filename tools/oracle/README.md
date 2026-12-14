# Golden fixture corpus & oracle harness (MM-T03)

Measurement truth for every `golden`-verification AC in the AM spec. Engine
code (MM-T04+) asserts measured metrics against `fixtures/expected/golden.json`
within `fixtures/expected/tolerances.json` — never against values re-derived
from the implementation itself. Never widen a tolerance to make a test pass:
fix the engine or update the spec with an explicit decision.

## Layout

| Path | Contents |
|---|---|
| `fixtures/audio/` | 8 singles: EBU-style conformance sine, 40 Hz / 1 kHz / 10 kHz sines, pink −20 LUFS, 0 dBFS square, gated program, white-burst program (mono + stereo, 48 kHz/16-bit) |
| `fixtures/album-loud-quiet-12/` | 12-track loud/quiet album fixture, I targets −11…−24 LUFS (3 loud / 3 quiet / 1 clip chip under OQ-10 thresholds) |
| `fixtures/pairing-mixed/` | WAV/MP3 pairs + unpaired MP3 (format-pairing scenarios) |
| `fixtures/pairing-mismatch/` | EC-AM-01 stem-mismatch pair (same stem, 6 s vs 10 s) |
| `fixtures/expected/golden.json` | Per-fixture oracle values: ffmpeg ebur128 I/LRA/TP, ST anchors, 5-band table, sha256, container facts, cross-checks (pyloudnorm, scipy 4×-oversampled TP), album derived stats + predicted OQ-10 chips, physics invariants |
| `fixtures/expected/tolerances.json` | Spec tolerances: ±0.1 LU integrated/ST, ±0.5 LU LRA, ±0.1 dBTP + cross-check policy |

## How the oracle works

- **Truth**: ffmpeg `ebur128` (BS.1770-4, libebur128-family gating) at
  0.01-precision summary + per-frame `lavfi.r128.S` ST series.
- **Cross-checks** (recorded, not gates): pyloudnorm integrated
  (agrees ≤0.1 LU on all fixtures); pyloudnorm LRA and scipy TP are advisory —
  LRA gate/percentile and TP interpolators have known implementation
  variance (up to ~1.9 LU / ~0.4 dB on steady tones).
- **Physics invariants** asserted at build time: 0 dBFS square TP overshoot
  ≥ +0.1 dBTP; 10 kHz shelf K-weight lift ≥ 3 LU; 40 Hz / 10 kHz band
  dominance ≥ 20 dB.

## Reproducibility

All material is deterministic: numpy PCG64 seeds in `catalog.py`, Voss-McCartney
pink, two-pass linear gain targeting (hits design LUFS exactly at ffmpeg's
0.01 quantization). `verify_golden.py --regen-check` regenerates the corpus
into a temp dir and byte-diffs against committed fixtures — currently
bit-identical for all 26 files.

## Commands

```bash
python tools/oracle/generate_fixtures.py   # regenerate corpus (deterministic)
python tools/oracle/build_golden.py       # re-measure -> golden.json + tolerances.json
python tools/oracle/verify_golden.py      # CI gate: integrity + self-drift + cross-checks
python tools/oracle/verify_golden.py --regen-check --json report.json
python -m pytest tests/e2e/test_golden_corpus.py   # same gate as pytest
```

Requires: ffmpeg (8.0.1 pinned for the committed goldens), Python with
numpy/scipy/pyloudnorm. Changing the ffmpeg toolchain requires a goldens
regeneration commit (the verifier's self-drift check ±0.01 pins it).

## Toolchain pinned for committed goldens

ffmpeg 8.0.1-full_build (gyan.dev), numpy 2.5.4, scipy 1.18.1,
pyloudnorm 0.2.0, Python 3.14.9.
