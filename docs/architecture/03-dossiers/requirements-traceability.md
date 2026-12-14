# L3 Dossier — Requirements Traceability + Open Questions

Authority: `docs/OWNER-FEATURE-LIST.md` (verbatim, 2026-11-27, repo 8f93167). Nothing outside this
file is scope. Map: requirement line → module (from [system-architecture](../02-analysis/system-architecture.md)) → milestone.

## Analysis & measurement
| Requirement | Module | M |
|---|---|---|
| Batch-scan album/discography in seconds; drag-drop; Analyze Folder/Files | store.scan + engine.pool + ui.shell | M1 |
| WAV/AIFF/FLAC/MP3 | decoder (JUCE built-ins) | M1 |
| WAV+MP3 pair → one track; prompt on mixed lossy/lossless | album-model.pair + variants table | M1 |
| EBU R128 integrated LUFS, 100% offline | engine.loudness (libebur128) | M1 |
| Per track: LUFS, dBTP, LRA, ST-over-time, PSR, 5-band | engine.loudness + engine.spectral; series grid | M1 (bands M4) |
| Per album: mean, spread, full change history between runs | album-model + runs/measurements history | M2 (history view M7) |
| Incremental Refresh; smooth with hundreds of tracks | cache key + pool (ADR-0003) | M1 |

## Comparison & context
| Requirement | Module | M |
|---|---|---|
| Compare to album's own average (no −14 dogma) | album-model aggregate | M2 |
| Reference track/album; compare loudness/dynamics/bass/spectrum; toggle; Spectrum/Loudness/Both | reference_links + ui.spectrum | M7 |
| Custom LUFS target (click album average, type number) | albums.custom_target_lufs | M2 |
| Alert chips Loud/Quiet/Clip; filter; acknowledge per colored value | alert-engine + acknowledgements | M3 |
| Exclude from average; A/B exclusion switch | tracks.excluded + albums.ab_exclude_off | M3 |

## Visualization
| Requirement | Module | M |
|---|---|---|
| DJ-style tinted waveforms (blue/green/amber) | engine.waveform + palette system | M2 |
| Sortable tracklist + Track Details w/ stats & suggestions | ui.tracklist/details | M2 (suggestions M8) |
| Visual EQ spectrum always-on; per-track vs album-band | engine.spectral + ui.spectrum | M4 |
| 7 palettes × dark/light; custom palette = Unlimited tier | palette system (custom palette deferred) | M8 |
| Customizable view columns | settings.view_columns_* | M8 |
| App-wide zoom Cmd+/−/0 persist | settings.zoom (note: Windows = Ctrl; see OQ-8) | M8 |

## Workflow
| Requirement | Module | M |
|---|---|---|
| Trim: instant readings, no re-analyze; album shortcuts; A/B | series re-windowing (ADR-0003) | M6 |
| Spot markers: S at playhead, spectrum+S freq, right-click, notes | spots + player | M5 |
| Integrated player listen-back/sequencing | player | M5 |
| Spot Report: interactive HTML-style + copy-paste; alert counts; filterable | report (self-contained HTML) | M8 |
| Mix Suggestions dismissable/restorable | suggestions table + rule engine | M8 |
| Recent Albums (last 10) | settings.recent_albums | M8 |
| Add Tracks to open analysis (grow across folders) | album import + runs | M7 |
| Full history across re-masters; readable after free tracks run out | history view (free-tier clause deferred — see non-goals) | M7 |

## Reference-product facts → posture
Native desktop/offline ✓ (v1 exactly). macOS 13+ parity → post-v1. Free tier / packs / Unlimited /
2-computer activation / free-track counting → **deferred whole (license/paywall infra flagged in
[nongoals](../01-summary/milestones-and-nongoals.md))**. Update/license/usage network → deferred.

## Open questions (gaps found; do NOT silently invent)
- **OQ-1 — 5-band crossover frequencies.** Owner list names bands (sub/bass/low-mid/high-mid/high) but no edges. Proposed default 20–60–250–2k–6k–20k Hz; exposed as settings; needs owner confirm.
- **OQ-2 — PSR definition variant.** Community: `max(short-term) − integrated` (adopted) vs momentary-max variant. One-line change in alert/pipeline; confirm.
- **OQ-3 — Alert thresholds** (Loud/Quiet ±LU vs album; Clip dBTP). Defaults proposed (±1.5 LU, −0.3 dBTP, band 3.0 LU); all already settings keys.
- **OQ-4 — Album average convention.** Arithmetic mean of LUFS (adopted) vs energy mean; affects tint anchors; confirm with owner ear.
- **OQ-5 — JUCE 9 license entitlement.** equinox repos use JUCE 9.0.4 — confirm current tier (Starter ≤$20k free / Indie ≤$300k $800 perpetual / Pro). Internal dogfood needs nothing; external release needs the tier before shipping.
- **OQ-6 — >2-channel files.** v1 plan: mono/stereo measure; surround skipped/flagged. Owner uses stems/albums — presumably stereo-only; confirm.
- **OQ-7 — WAV+AIFF / FLAC+MP3 pairs.** Requirement names only WAV+MP3 pairing; schema generalizes; decide policy (adopt: pair any lossless+lossy same-stem).
- **OQ-8 — Zoom shortcuts.** Owner list writes Cmd±0 (macOS muscle memory); Windows build = Ctrl±0 — trivial but flag so owner isn't surprised.
- **OQ-9 — Report "interactive HTML" depth.** Assumed single self-contained file (embedded JSON/JS, offline-openable); confirm interactivity level (filter tabs? spot hover?).
- **OQ-10 — Clip chip source.** True-peak-only (adopted) vs sample-peak too; and whether Clip keys off absolute 0 dBTP or album-relative — adopted absolute with setting.

## SOURCES
- Left column quotes/paraphrases are line-faithful to `docs/OWNER-FEATURE-LIST.md` (read fully in-session; 47 lines).
- Module names: [system-architecture](../02-analysis/system-architecture.md) containers table.
- Milestone names: [milestones spine](../01-summary/milestones-and-nongoals.md).
