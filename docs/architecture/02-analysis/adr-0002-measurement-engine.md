# ADR-0002: Measurement engine — vendored libebur128, ffmpeg as CLI oracle only

**Status:** Accepted (2026-12-02)

## Context
The product's credibility is its numbers: integrated LUFS, LRA, true peak, short-term series per
EBU R 128 / BS.1770-4 / Tech 3341. Owner list says "industry-standard engine". This machine has
ffmpeg 8.0.1 (gyan full build — GPL-enabled, static) on PATH.

## Decision
Vendor `jiixyj/libebur128` (MIT) into `third_party/`, static-link, wrap behind `engine.loudness`.
Every measurement in M0/M1 must match an **oracle corpus** generated with
`ffmpeg -af ebur128=peak=true` / `loudnorm=print_format=json` within 0.1 LU / 0.1 dBTP.
ffmpeg is never linked, never shipped; invoked as a subprocess in dev scripts only.

## Alternatives
- **ffmpeg libav* as primary** — rejected: installed build is GPL-config (unshippable); an LGPL
  custom build adds a maintenance artifact for zero measurement gain; C-API churn.
- **Custom BS.1770 implementation** — rejected as primary: gating + BS.1770-3 oversampling FIR is
  exactly where hand-rolls silently drift; no conformance suite. Kept only for what libebur128
  doesn't do: 5-band STFT, spectrum frames, waveform buckets, re-gating stored grids.
- **pyloudnorm** — rejected for runtime (perf); used to generate oracle corpora.

## Consequences
- MIT attribution in docs/THIRD_PARTY_LICENSES.md; static link → no distribution obligations.
- libebur128's grid conventions (100 ms updates, 400 ms/3 s windows) become the internal truth —
  documented in [measurement-pipeline](measurement-pipeline.md).
- Oracle corpus is a repo asset (fixtures + expected JSON) ⇒ regression protection for M2+ refactors.
- PSR and band math are ours on top; ambiguity logged as OQ-1/OQ-2, values exposed as settings.
