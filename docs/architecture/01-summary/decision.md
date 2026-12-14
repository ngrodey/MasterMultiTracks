# L1 — Stack Decision (summary layer)

Status: **DECIDED 2026-12-02**. Details: [`../02-analysis/stack-evaluation.md`](../02-analysis/stack-evaluation.md);
formal ADRs: [ADR-0001](../02-analysis/adr-0001-application-stack.md), [ADR-0002](../02-analysis/adr-0002-measurement-engine.md), [ADR-0003](../02-analysis/adr-0003-analysis-cache-and-series.md).

## The decision

| Layer | Choice | Cost |
|---|---|---|
| App framework | **JUCE 9.0.4** (exactly the version the owner's existing plugin repos pin), C++20, CMake FetchContent | JUCE 9 EULA tier — free Starter ≤$20k revenue; Indie $800/dev perpetual ≤$300k; Pro $3,500 perpetual beyond. **License entitlement = open question OQ-5** |
| Compiler/build | **MSVC 14.35 (VS Community 2022 17.5.33530.505) + CMake 4.4.4** — both installed and already building JUCE 9.0.4 FetchContent projects on this machine | $0 |
| Loudness core | **libebur128** (MIT) vendored — integrated LUFS, LRA, short-term/momentary series, BS.1770-3 true-peak FIR | $0 |
| Decode WAV/AIFF/FLAC/MP3 | **JUCE built-in codecs** (`WavAudioFormat`, `AiffAudioFormat`, `FlacAudioFormat`, `MP3AudioFormat`) — no ffmpeg dependency at runtime | $0 |
| Spectrum / 5-band | `juce::dsp::FFT` (8192-pt Hann, 100 ms hop) → power → band sums + log-spaced spectrum frames | $0 |
| Storage | **SQLite** (amalgamation, public domain) — single app DB at `%APPDATA%\MasterMultitracks\` | $0 |
| Playback | `juce::AudioDeviceManager` (WASAPI shared / ASIO optional) + `AudioProcessorPlayer` | $0 |
| Validation oracle | Installed **ffmpeg 8.0.1** `-af ebur128` / `loudnorm` CLI — dev/test golden values only. **Never shipped** (the installed build is GPL-enabled static) | $0 |

## Decisive evidence (all probed 2026-12-02, see [toolchain dossier](../03-dossiers/toolchain-probe.md))

1. **The JUCE toolchain is literally shipping software on this machine.** `equinox-dpeq` and
   `equinox-spatial` pin JUCE 9.0.4 via CMake `FetchContent`, have built artefacts on disk, and
   their `.vst3` outputs are installed in the shared VST3 directory. Capability envelope: matched, not assumed.
2. **The alternatives all start from an absent toolchain**: no `rustup`/`cargo` (Tauri path), no Qt
   install or `qmake` (Qt path), and Python 3.14.9 has **none** of PySide6/numpy/scipy/PyAV/pyloudnorm
   installed — the "prototyping path" would first be an install-and-package project, not a prototype.
3. **Decode breadth is a solved problem in JUCE** (all four required formats built-in, all platforms),
   so no ffmpeg runtime linking and its LGPL/GPL distribution obligations are ever incurred.
4. **Measurement correctness is borrowed from a tested implementation** (libebur128, MIT, true-peak
   conformance tests) instead of hand-rolling BS.1770 gating/oversampling — the highest-risk
   correctness area of the product.
5. **macOS port cost collapses to near-zero incremental architecture**: owner's own stated plan
   (`H:\VSTDevelopment\IDEA.md`: "VST tools ... on MAC and WINDOWS") and JUCE's same-codebase model.

## Perf verdict (hundreds-of-tracks batch)

Estimated ≈3–10 s worst-case per 3-min track single-core (MP3 decode dominates), → **100 tracks in
~1–2 min on 8 cores** with a decode pool; incremental Refresh re-measures only size+mtime-changed
files and reuses stored series for the rest. Trim and album re-aggregation never re-decode
(ADR-0003). Budget arithmetic: [measurement-pipeline](../02-analysis/measurement-pipeline.md#performance-budget).

## Top risks

| # | Risk | Mitigation |
|---|---|---|
| R1 | JUCE license entitlement unknown (owner's existing licence tier, revenue bracket) | Confirm before any external distribution; internal dogfood is unambiguously fine (no conveyance). OQ-5 |
| R2 | Hand-rolled band/PSR semantics diverge from owner expectation | Defaults declared as settings, golden-corpus cross-checked vs ffmpeg oracle in M0/M1; OQ-1..3 |
| R3 | VS 17.5 (2023) is older; JUCE 9 wants a current MSVC — 14.35 supports C++17/20 fine, but an IDE update may be needed eventually | Pin JUCE 9.0.4 (already proven with this exact toolchain) |
| R4 | C++ iteration speed vs UI-heavy feature list | Hard module boundaries + series-cache design keeps UI work at data-consumption level; milestone spine front-loads engine |
| R5 | SQLite BLOB growth (spectrum frames × hundreds of tracks) | Quantized uint16 frames, ~<150 KB/track, DB <100 MB at 500 tracks; retention policy per album |

## What would reverse this decision

- Owner revenue already >$300k/yr **and** unwilling to pay Pro tier → reconsider Qt (LGPL) as UI host
  with the same C++ engine core (the engine/decoder/measurement layers are framework-agnostic by design).
- Requirement shift to web/cross-platform-first UI (team web skills, plugin shell) → Rust core + Tauri
  becomes competitive **if** Rust toolchain adoption is accepted.
- Product pivot to shipping the analyzer as a plugin inside DAWs → JUCE remains correct anyway.
