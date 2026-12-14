# L2 — Stack Evaluation (full comparison)

Product shape being served (from `docs/OWNER-FEATURE-LIST.md`): native Windows 10/11 x64 desktop app;
fully offline; batch-scans hundreds of tracks; EBU R128 LUFS + true peak + LRA + PSR + 5-band tonal
balance; short-term loudness over time; waveform + always-on spectrum rendering; embedded playback;
SQLite-grade persistence for history/spots/acks; later macOS port; commercial closed-source distribution.

Machine facts below are probe-verified 2026-12-02 — raw output in
[`../03-dossiers/toolchain-probe.md`](../03-dossiers/toolchain-probe.md).

## 1. Decision matrix

Criteria weighted for *this* product and *this* machine. ★ = decisive for/against.

| Criterion (weight) | (a) JUCE 9 / C++ | (b) Rust core + Tauri | (c) Qt 6 / C++ (widgets or QML) | (d) Python + PySide6 + ffmpeg |
|---|---|---|---|---|
| Decode breadth WAV/AIFF/FLAC/MP3 (high) | ★ built-in all four (`WavAudioFormat`, `AiffAudioFormat`, embedded flaclib `JUCE_USE_FLAC`, software `MP3AudioFormat`) — docs.juce.com verified | symphonia (MPL-2.0): WAV/FLAC good; AIFF partial; MP3 decode historically incomplete → likely bundle ffmpeg (licensing + FFI cost) | No decode stack; pull ffmpeg (LGPL build) or TagLib+drlibs+minimp3 patchwork | PyAV/libav *or* ffmpeg CLI — breadth fine, but ffmpeg is then a **runtime dependency** |
| Measurement engine (high) | ★ libebur128 (MIT) vendored as-is; exact C linkage; true-peak FIR per BS.1770-3 | `ebur128` crate quality unknown; else FFI to the same C lib anyway | Same C lib linkable — equal | pyloudnorm (MIT) + ffmpeg `ebur128` filter — equal *values*, but GIL-bound batch perf |
| Batch perf, hundreds of tracks (high) | ★ native, SIMD-friendly; measured class: decode+measure 3–10 s/track/cores → minutes per album | equal (native) | equal (native) | ★ risk: 3–10× slower, GIL, memory; ffmpeg-subprocess helps but churns processes; "stays smooth with hundreds of tracks" at risk |
| Waveform/spectrum rendering (high) | ★ `juce::Graphics` + OpenGL; owner already writes JUCE custom UI in equinox plugins | Web canvas fine (fast enough for 2D) but Tauri IPC marshals series data across boundary every interaction | QPainter/QML canvas OK; custom paint heavier | QPainter OK; matplotlib non-starter for interactive; PyQt custom paint verbose |
| Playback (medium) | ★ `AudioDeviceManager` WASAPI/ASIO, `AudioProcessorPlayer`, sample-accurate seek | rodio/cpal serviceable; device management DIY | QtMultimedia weak device story (no ASIO) | no robust pro-grade device mgmt |
| Windows toolchain on THIS machine (decisive) | ★★ MSVC 14.35 + CMake 4.4.4 installed; **JUCE 9.0.4 FetchContent builds already on disk; two owner-built VST3s installed in shared VST3 dir** | ✗ no rustup/cargo — toolchain install + new language adoption in team | ✗ no Qt install; offline installer + license ceremony | △ Python 3.14.9 present but PySide6/numpy/PyAV **all absent**; PyInstaller packaging of Qt+numpy is the classic failure zone |
| Licensing for closed-source commercial (high) | ★ JUCE 9 EULA: Starter free ≤$20k rev; Indie $800 perpetual/dev ≤$300k; Pro $3,500 perpetual; AGPLv3 alt (unusable closed-source). Cost known & capped | ★ clean (MPL/BSD/MIT crates; no copyleft if ffmpeg avoided) | LGPL fine with dynamic linking, but ffmpeg-as-runtime must be an LGPL-configuration build (installed one is GPL — can't ship) | clean libs, but GPL ffmpeg runtime taints distribution if linked; process-isolation OK |
| macOS port cost (medium) | ★ same codebase, owner's plugin repos already target MAC+WINDOWS per `VSTDevelopment/IDEA.md` | good (Tauri) but second UI runtime (WKWebView) | good (Qt) but no team track record | △ packaging/CPython version fragility |
| Team capability envelope (decisive) | ★★ owner demonstrably writes JUCE/CMake/C++ daily (two shipped plugins) | ✗ no Rust presence anywhere on machine | ✗ no Qt presence | owner writes Python (Bitty Studio) — strong for oracle scripts, not chosen for the product |

**Verdict: (a) JUCE 9.0.4 / C++20.** (d) survives *inside* the plan in its natural role: Python +
ffmpeg as the **golden-value oracle and spot-check scripts** for M0/M1 (never shipped, never linked).
(b)/(c) rejected primarily on capability-envelope + absent-toolchain grounds, not on merit; their
rejection rationale is re-checked by the reversal triggers in [`../01-summary/decision.md`](../01-summary/decision.md).

## 2. Measurement-engine options (independent of app framework)

| Option | Correctness | Cost | Verdict |
|---|---|---|---|
| **libebur128 (jiixyj), MIT** | BS.1770-3 momentary/short-term/integrated gating, LRA per EBU Tech 3341, 4×-oversampling true-peak FIR with conformance tests | MIT — zero friction, static link | **CHOSEN (ADR-0002)** |
| ffmpeg `loudnorm`/`ebur128` filter as library | Values trustworthy (it's the industry cross-check) | LGPL *configuration* required to ship; installed 8.0.1 build is GPL-full static — shipping it is a licensing act; C-API maintenance burden | **Rejected as primary; kept as CLI oracle** (run as separate process, no linking → no taint) |
| Custom BS.1770 implementation | Full control of grids (needed anyway for *band* and *series* work) | Hand-rolled gating/oversampling = the product's highest correctness risk, no conformance | **Rejected as primary; custom DSP only where libebur128 doesn't reach**: 5-band STFT, spectrum frames, waveform buckets, re-gating from stored series |
| pyloudnorm (reference impl) | Mirrors the spec text; slow | MIT | **Rejected for product; used to generate oracle corpora in dev** |

## 3. Licensing table (closed-source commercial distribution, Windows first)

| Dependency | License | Obligation when statically linked & shipped |
|---|---|---|
| JUCE 9.0.4 | JUCE EULA / AGPLv3 dual | Paid tier by revenue bracket (Starter/Indie/Pro above) **or** open-source under AGPL (rejected). Sole ongoing cost line. OQ-5 |
| libebur128 | MIT | none (attribution in docs) |
| SQLite amalgamation | Public domain | none |
| flaclib (embedded in JUCE) | BSD-3 | none (attribution) |
| MP3 decode in JUCE | JUCE-embedded software decoder | no Fraunhofer royalty for *decoding* distributed content in this class of app — flag: owner should confirm MP3 *format* royalty posture at scale (Hot Spotter ships MP3 support too). Low risk, noted |
| ffmpeg 8.0.1 (gyan full build) | GPL-enabled | **NOT SHIPPED.** Dev-machine oracle only |
| Steinberg VST3 headers | (not needed — app is not a plugin) | n/a |

## 4. Perf analysis pointer

Decode-pool sizing, per-track cost arithmetic, STFT cost, and series storage budgets:
[`measurement-pipeline.md#performance-budget`](../02-analysis/measurement-pipeline.md#performance-budget).
Headline: batch of 100×3-min tracks ≈ 1–2 min cold on 8 cores; warm Refresh ≈ metadata-scan only;
Trim/A-B/exclusion re-aggregation are O(series) integer/float passes, never decode.

## SOURCES
- Machine probes (versions/absences): [`../03-dossiers/toolchain-probe.md`](../03-dossiers/toolchain-probe.md).
- `H:\AI Projects\equinox-dpeq\CMakeLists.txt`, `...\equinox-spatial\CMakeLists.txt` — JUCE 9.0.4 FetchContent pin; artefacts under their `build-*` dirs; installed VST3s in `C:\Program Files\Common Files\VST3`.
- juce.com/get-juce + juce.com/legal/juce-9-licence (retrieved 2026-12-02) — tier table cited above.
- github.com/jiixyj/libebur128 (retrieved 2026-12-02) — "All source code is licensed under the MIT license"; true-peak FIR + conformance tests.
- docs.juce.com `juce_audio_formats` (retrieved 2026-12-02) — `JUCE_USE_FLAC 1` ("available on all platforms", embedded flaclib), `JUCE_USE_MP3AUDIOFORMAT 1` (software decoder), `AiffAudioFormat`, `WavAudioFormat`.
