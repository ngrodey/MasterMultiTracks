# L1 — Milestone Spine & v1 Non-Goals

Spine runs core-scan → dogfood → feature parity → polish. Every milestone is independently
demo-able and maps to modules in [`../02-analysis/system-architecture.md`](../02-analysis/system-architecture.md).
"Dogfood line" = the minimal set that gives the owner a usable internal build
(scan a real album folder, see tinted waveforms + alerts) — the MM-PLAN card's dogfood milestone.

## Spine

| M | Name | Scope (must-haves) | Done when |
|---|---|---|---|
| **M0** | Bootstrap + oracle | CMake app target with JUCE 9.0.4 FetchContent (clone the `equinox-dpeq` pattern), vendor libebur128 + sqlite3 amalgamation; build a golden corpus: ~10 files (WAV/AIFF/FLAC/MP3, incl. a known R128-conformance file) with expected values from `ffmpeg -af ebur128` | App window opens, plays nothing, prints LUFS for one file matching oracle ≤0.1 LU / 0.1 dBTP |
| **M1** | Core scan & measurement | Folder import (Analyze Folder + drag-drop), pair detection (WAV+MP3 same stem → one track, lossy/lossless mix prompt), decode pool, integrated/LRA/TP/PSR + momentary/short-term 100 ms series, SQLite schema v1 + size+mtime incremental cache, Refresh Analysis | 50-track album scans <2 min; second Refresh re-measures 0 files when nothing changed |
| **M2** | Tracklist, waveforms, album context | Peak/RMS bucket waveform series (stored), tinted DJ-style waveforms (blue/green/amber vs album mean), sortable list, Track Details pane, album mean/spread, click album mean → custom LUFS target | Real album shows correct tint ordering at a glance |
| **M3** | **Dogfood cut-line:** alerts | Alert engine: Loud/Quiet/Clip chips from stats+album aggregates, clickable filtering, acknowledge (per-track, per-column), exclude-from-average + A/B switch | Owner scans a real album, sees tinted waveforms + alert chips, acknowledges a deliberate outlier, exclusion A-B flips coloring |
| **M4** | Spectrum + 5-band | STFT pipeline (ADR-0003 series), always-on Visual EQ spectrum view (per-track vs album-band comparison), 5-band tonal values + tint in list/details | Spectrum renders in real time for loaded track; band values match python-oracle spot check |
| **M5** | Player + Spot Markers | Transport (play/pause/seek/pos-follow), `S` marks timestamp at playhead, hover-spectrum+S marks frequency, right-click place, notes on spots, spot list | Mark-listen-annotate loop usable on one track |
| **M6** | Trim | Drag handles (in/out), instant re-read from stored series (no re-decode), album-wide trim shortcuts, A/B trimmed vs full, per-run "as trimmed" measurement rows | Trim a 3-min track: all stats + tints update <100 ms; A/B flips readings |
| **M7** | References + history + grow | Reference track/album load, compare loudness/dynamics/bass/spectrum overlay, toggle refs on/off, Spectrum/Loudness/Both mode, run history view (levels across re-masters), Add Tracks to open album across folders | Re-master comparison story demonstrable |
| **M8** | Reports + workflow polish | Spot Report export (self-contained interactive HTML + copy-paste text), Mix Suggestions (rule-based, dismiss/restore), Recent Albums (10), 7 palettes × dark/light, app zoom persist, customizable view columns | Full owner feature-list walkthrough except deferred items |
| **M9** | Distribution hardening | Installer (MSIX or Inno), icon/versioning, crash-minidump capture, perf pass on 300+ track discography, license banner if JUCE tier requires | Clean install/uninstall on a second Windows machine |

Beyond v1 (spine ends at M9): macOS port (M10+), license/paywall/free-track infra, custom-palette tier, update checker.

## Explicit v1 NON-goals (flagged)

1. **License / paywall / free-tier counting infrastructure — DEFERRED, flagged.** The owner list's
   free-tier rules (20 tracks, packs, 2-computer activation) are *commercial* requirements; the v1
   build assumes a single licensed internal/owner install. The storage schema reserves a
   `settings` KV and per-computer identity is **not** designed in v1 — adding it later is additive.
2. Online anything: update checks, usage reports, license servers (Hot Spotter is online-only for
   these; MasterMultitracks v1 is 100% offline — zero network code paths).
3. macOS build/toolchain (Hot Spotter parity; port cost analysed, not executed).
4. Custom color palette ("Unlimited tier" feature) — 7 stock palettes only.
5. Multichannel/surround loudness (BS.1770-4 5.1 channel weighting) — v1 = mono/stereo; >2ch files
   down-flag as unsupported pending OQ-6.
6. Any audio *editing*/processing export — trim is measurement-scoped; no render/export of trimmed audio.
7. Plugin (VST/AU) form of the app — standalone desktop app only.
8. FLAC/MP3/AIFF *writing* (read-only; no encode paths).

## SOURCES
- Requirement lines behind every row: [`../03-dossiers/requirements-traceability.md`](../03-dossiers/requirements-traceability.md) (maps OWNER-FEATURE-LIST.md line-by-line to milestones).
- Effort/perf grounding: [`../02-analysis/measurement-pipeline.md`](../02-analysis/measurement-pipeline.md) (perf budget), [`../03-dossiers/toolchain-probe.md`](../03-dossiers/toolchain-probe.md) (toolchain already present → M0 is hours, not days).
- Open questions that gate M4/M8 scope: OQ-1..OQ-10 in the traceability dossier.
