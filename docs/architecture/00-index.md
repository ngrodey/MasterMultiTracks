# MasterMultitracks — Architecture Pyramid (Index)

Mission: tech-stack evaluation with a DECISION, system architecture, and milestone spine
for MasterMultitracks — a desktop loudness/tone analysis app (Hot Spotter parity).
Authoritative requirements: [`docs/OWNER-FEATURE-LIST.md`](../OWNER-FEATURE-LIST.md) (repo git 8f93167).

**Decision in one line:** build on **JUCE 9.0.4 / C++20** (CMake + MSVC — the exact toolchain
already shipping the owner's `equinox-dpeq` / `equinox-spatial` VST3s on this machine), with
**libebur128 (MIT)** vendored as the measurement core, **SQLite amalgamation** as the store,
`juce::dsp::FFT` for spectrum/bands, and **ffmpeg CLI as dev-only oracle, never shipped**.

## Layers

| Layer | Path | What you'll find |
|---|---|---|
| L1 | [`01-summary/decision.md`](01-summary/decision.md) | The stack decision, decisive evidence, top risks, decision-reversal triggers |
| L1 | [`01-summary/milestones-and-nongoals.md`](01-summary/milestones-and-nongoals.md) | Milestone spine M0–M9, dogfood line, explicit v1 NON-goals (license/paywall deferred — flagged) |
| L2 | [`02-analysis/stack-evaluation.md`](02-analysis/stack-evaluation.md) | Full 4-candidate comparison matrix (JUCE / Rust+Tauri / Qt / Python+PySide6) across decode, measurement, perf, licensing, toolchain, macOS cost |
| L2 | [`02-analysis/system-architecture.md`](02-analysis/system-architecture.md) | C4 context→containers→components, module boundaries, threading model, Refresh Analysis data flow, failure modes |
| L2 | [`02-analysis/storage-schema.md`](02-analysis/storage-schema.md) | SQLite DDL: albums, tracks/variants, runs, measurements, series blobs, spots, acknowledgements, exclusions, settings |
| L2 | [`02-analysis/measurement-pipeline.md`](02-analysis/measurement-pipeline.md) | R128/LRA/PSR/TP/5-band math, grid design that makes Trim instant, perf budget, file-level pseudocode |
| L2 | [`02-analysis/adr-0001-application-stack.md`](02-analysis/adr-0001-application-stack.md) | ADR-0001 (accepted): JUCE 9.0.4/C++ |
| L2 | [`02-analysis/adr-0002-measurement-engine.md`](02-analysis/adr-0002-measurement-engine.md) | ADR-0002 (accepted): vendored libebur128; ffmpeg loudnorm rejected as primary |
| L2 | [`02-analysis/adr-0003-analysis-cache-and-series.md`](02-analysis/adr-0003-analysis-cache-and-series.md) | ADR-0003 (accepted): per-run series blobs in SQLite → trim/re-aggregation without re-decode |
| L3 | [`03-dossiers/toolchain-probe.md`](03-dossiers/toolchain-probe.md) | Raw machine probe output (2026-12-02): every version string this evaluation cites |
| L3 | [`03-dossiers/requirements-traceability.md`](03-dossiers/requirements-traceability.md) | Every owner requirement → module + milestone; consolidated open questions |

## SOURCES

- `docs/OWNER-FEATURE-LIST.md` (repo, git 8f93167) — verbatim owner requirements; the only scope authority.
- `03-dossiers/toolchain-probe.md` — direct terminal probes on this machine (SOUNDWAVE, Windows 11 24H2 build 26300): VS Community 2022 17.5.33530.505 / MSVC 14.35.32215, CMake 4.4.4, ffmpeg 8.0.1-full (gyan.dev), Node 22.23.2, Python 3.14.9; rustup/Qt/PySide6/sqlite3-CLI **absent**.
- `H:\AI Projects\equinox-dpeq\CMakeLists.txt` + `equinox-spatial\CMakeLists.txt` — FetchContent of JUCE **9.0.4**; built artefacts present; `equinox-dpeq-plugin.vst3` and `equinox-spatial-plugin.vst3` installed in `C:\Program Files\Common Files\VST3` (proves the JUCE toolchain works end-to-end on this machine).
- juce.com (get-juce / JUCE 9 EULA, retrieved 2026-12-02) — license tiers (Starter free ≤$20k revenue; Indie $800 perpetual ≤$300k; Pro $3,500 perpetual; AGPLv3 alternative).
- github.com/jiixyj/libebur128 — MIT license, BS.1770-3 true-peak FIR, conformance tests.
- docs.juce.com (juce_audio_formats) — native WAV/AIFF/FLAC/MP3 codecs built into JUCE on all platforms (`JUCE_USE_FLAC`, `JUCE_USE_MP3AUDIOFORMAT`).

## Reading order

Decision first (L1 decision), then whether the spine is buildable (L1 milestones), then
drill into the layer the next question needs: "why not X" → stack-evaluation;
"what do I build in module Y" → system-architecture; "what are the numbers stored where" →
storage-schema + measurement-pipeline; "is this machine claim real" → toolchain-probe.
