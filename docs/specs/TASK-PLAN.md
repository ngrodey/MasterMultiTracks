# TASK-PLAN — MasterMultitracks MVP (executable decomposition)

Planning document only — the planner + orchestrator create kanban cards from these entries.
Each entry is one buildable card: scope, done-criteria, deps. Sizes: S ≤ 1 day, M ≤ 3 days,
L ≤ 1 week (single-owner pace). Commit prefixes per `./WORKER-DIRECTIVES.md`.

**Stack decision (OQ-01 ANSWERED — ADR-0001, `docs/architecture/02-analysis/adr-0001-application-stack.md`):
JUCE 9.0.4 / C++20**, MSVC + CMake; engine = pure C++ library targets with vendored libebur128
(ADR-0002); UI = JUCE components (no webview); store = SQLite amalgamation; ffmpeg CLI is a
dev-only oracle, never shipped. The former Tauri 2/Rust/React default in `./00-index.md` (OQ-01)
is **superseded**. As predicted here, the override re-anchors only MM-T01/T02 internals (crate →
C++ static lib target, React view → JUCE component); card boundaries are unchanged. Amendments
carried by MM-T00 (docs-only, per `docs/PLAN.md` §1 reconciliation register): Playwright →
componentID harness (R-2), multichannel v1 scope (R-4), MM-T33 update-wiring deferral (R-3).

Waves are dependency layers, not timeboxes. Within a wave, cards are parallelizable except where
deps say otherwise.

---

## Wave 0 — Foundations

### MM-T00 `specs` — Stack amendment (docs-only) — S — deps: none
Scope: this amendment — re-anchor the header/OQ-01 premise to JUCE (ADR-0001); MM-T32 harness
re-note componentID (R-2); MM-T04/OQ-23 multichannel v1 scope (R-4); MM-T33 update-wiring
deferral (R-3).
Done: docs commit; no code; AC → card matrix untouched. (No ACs — docs-only amendment card,
excluded from matrix coverage; kanban-executed per `docs/PLAN.md` §5.)

### MM-T01 `app` — Stack confirmation + repo scaffold + CI — L — deps: OQ-01 (answered: ADR-0001, JUCE 9.0.4/C++20)
Scope: Create the app skeleton (window opens, empty album view placeholder), engine library
boundary (pure C++ static-lib targets with no UI/DB/network imports), SQLite store target
(amalgamation), CI pipeline
(build, unit, golden, e2e stages, Windows runner), commitlint enforcing area prefixes, engine
purity guard test (import-graph check), config file for alert thresholds (OQ-10).
Done: Windows build launches and shows shell; CI green on empty test suites; purity guard fails
a deliberately-violating probe PR; commitlint rejects a bad message.
Spec: AM NFR-2, WORKER-DIRECTIVES (all sections). OQ-01 is answered (ADR-0001); the executable
kanban card scope is `docs/PLAN.md` §5 MM-T01 (JUCE re-anchored).

### MM-T02 `analysis` — Decode layer (WAV/AIFF/FLAC/MP3) — M — deps: T01
Scope: Decoder facade → f64 PCM + duration + channel config + sample rate; error type for
corrupt/unsupported; streaming read API (windowed) for the engine.
Done: AC-AM-005..007 decode halves; corrupt fixture yields structured error, never panics.
Spec: AM-02.

### MM-T03 `analysis` — Golden fixture suite + reference harness — M — deps: T01
Scope: Generate/check-in fixtures: R 128 compliance signals, sines (40 Hz, 1 kHz, 10 kHz), pink
noise, 0 dBFS square, gated program material, deliberately-loud/quiet album fixture (12 tracks),
mixed-format fixture (pairs + unpaired MP3), mismatch-stem fixture (EC-AM-01). Reference values
from ffmpeg `ebur128`/pyloudnorm stored as JSON; tolerance table (±0.1 LU integrated/ST, ±0.5 LU
LRA, ±0.1 dBTP); golden test harness.
Done: harness runs in CI, fixtures + reference JSON committed; fixture generator script
reproducible.
Spec: AM-05 (verification substrate for T04–T07).

### MM-T04 `analysis` — Engine: BS.1770-4 loudness (integrated, LRA, ST series) — L — deps: T02, T03
Scope: K-weighting, gating, integrated, LRA, ST series (3 s/100 ms, OQ-06); mono/stereo
BS.1770-4 weights — files with >2 channels are marked unsupported per v1 scope (OQ-23 amendment,
PLAN R-4); −99.9 silence floor semantics (EC-WF-02).
Done: AC-AM-013, -014, -016, -019, -007.
Spec: AM-05.

### MM-T05 `analysis` — Engine: true peak (4× oversampled) — M — deps: T02, T03
Scope: BS.1770-4 4×-oversampled peak over all channels; per-window TP estimates for tile clip
accents (used by VZ-01).
Done: AC-AM-015; square-wave fixture ≥ +0.1 dBTP.
Spec: AM-05.

### MM-T06 `analysis` — Engine: 5-band tonal balance + PSR + spectrum artifact — M — deps: T02, T03
Scope: Zero-phase band filters (OQ-08 boundaries), band RMS levels, PSR = TP − Max S (OQ-07),
log-spaced STFT magnitude average artifact for the spectrum curve (display substrate for VZ-03).
Done: AC-AM-017, -018; spectrum artifact deterministically reproducible.
Spec: AM-05, VZ-03 substrate.

### MM-T07 `analysis` — `analyze_track()` orchestration + measurement store artifacts — M — deps: T04, T05, T06
Scope: One pure call: file → MeasurementBundle (all metrics, ST series, band levels, spectrum
artifact, decode metadata); JSON/BLOB serialization contract consumed by the store; trim-region
variant (region parameters) so WF trim recompute reuses the same code path.
Done: bundle golden test on all fixtures; region-parameterized re-measure equals golden of
manually-cut fixture (AC-WF-001 substrate); determinism test AC-AM-019.
Spec: AM-05, WF-01 substrate.

### MM-T08 `app` — SQLite schema + persistence service — M — deps: T01
Scope: Tables: albums(roots, custom_target, ab_switch, created), tracks(path, kind, pair_id,
primary, trim_in/out, excluded, missing), measurement_bundles(run_id, track, file, bundle),
runs(album, ts, counts), acknowledgements, markers(notes), suggestions_dismissed, references,
recent_albums, settings, accounting_rows (AM §6 reservation). Repository API + migrations.
Done: CRUD round-trip tests; migration up/down; AC-AM-022 substrate; accounting row written per
run (no gating).
Spec: AM-06, CC-04/05, WF-08 persistence substrate.

### MM-T09 `analysis` — Folder scanner, pairing, mixed-format detection — M — deps: T02, T08
Scope: Enumerate + format filter; pair detector (OQ-03 rules incl. EC-AM-01..04); recursive
discography mode (AC-AM-003); mixed-folder predicate (OQ-05) producing prompt payload;
ignore-list vs failed-files report.
Done: AC-AM-006, -008, -010; EC-AM-01..04 unit tests; prompt payload unit tests.
Spec: AM-02, AM-03, AM-04.

### MM-T10 `analysis` — Incremental refresh service — M — deps: T07, T08
Scope: (mtime,size) change detection; diff plan → measure only changed/new; missing-file
handling (EC-AM-07); queue semantics (EC-AM-10); unchanged bundles untouched (AC-AM-025).
Done: AC-AM-024, -025 (small fixture perf; real perf in T34).
Spec: AM-07.

## Wave 1 — Album view (first end-to-end value)

### MM-T11 `app` — Shell + drop/pick + analyze pipeline → album view — M — deps: T09, T10, T08
Scope: Drag-drop + Analyze Folder/Files → scan → live streaming tracklist; mixed-folder prompt
modal wired (options behavior); failed/skipped sections; album header (name, avg, spread,
mixed-format chip).
Done: AC-AM-001..004 (004 provisional), AC-AM-011, -012; e2e "drop fixture folder → 12 rows".
Spec: AM-01, AM-04.

### MM-T12 `compare` — Stats/target engine — M — deps: T08, T10
Scope: Live computation service: album average, spread, band means over included set; custom
target (OQ-13 validation); exclusion A/B resolution; single resolved pipeline
target → included set → active trim version (EC-WF-04).
Done: AC-CC-001, -014; AC-CC-009 validation unit; pipeline resolution unit matrix.
Spec: CC-01, CC-03, CC-05 (logic half).

### MM-T13 `viz` — Sortable tracklist + tinted waveforms — L — deps: T11, T12, T07
Scope: Virtualized rows from bundle artifacts; tile tint (OQ-14); sort by all stat columns;
re-tint on target/AB/trim/palette change (< 500 ms visible rows).
Done: AC-VZ-001, -002, -004, -003 (provisional perf, final T34); sort persistence.
Spec: VZ-01, VZ-02 (list half).

### MM-T14 `viz` — Track Details pane — M — deps: T13
Scope: Full stats block, pair secondary toggle (OQ-04), reference block placeholder, suggestions
slot, trim UI slot (T24 mounts here), marker overlays slot (T26 mounts here).
Done: AC-VZ-005 (half — Details side), AC-AM-009.
Spec: VZ-02.

### MM-T15 `compare` — Alert engine + chips + acknowledge — M — deps: T12, T13
Scope: Threshold evaluation (config values, OQ-10); Loud/Quiet/Clip chips on rows; colored
Gain/Bass/Sub values; chip click filter (OR); acknowledge on colored-value click + dimmed entry
+ undo (OQ-11); ack persistence; alert counts API (used by reports).
Done: AC-CC-010..013; EC-CC-03..05 units.
Spec: CC-04.

### MM-T16 `compare` — Exclusion UI + A/B switch — S — deps: T12, T13
Scope: Per-track exclude toggle; A/B two-state control; excluded marks in both states; blocked
state EC-CC-07.
Done: AC-CC-015, -016 e2e; EC-CC-06..08.
Spec: CC-05.

### MM-T17 `compare` — Custom target inline editor — S — deps: T12
Scope: Click album average → inline edit; validation; reset-to-average; persist.
Done: AC-CC-007, -008, -009.
Spec: CC-03.

## Wave 2 — Context & visualization depth

### MM-T18 `analysis` — Mixed-format display polish + relocate flow — S — deps: T11
Scope: Pair badge rendering rules, skipped/failed lists, "relocate folder" prompt (OQ-02) on
missing roots.
Done: pair badge e2e; relocate round-trip preserves tracks.
Spec: AM-03/04 UI, OQ-02.

### MM-T19 `compare` — Reference tracks — M — deps: T14
Scope: Load file/folder as references; reference cards (LUFS/LRA/PSR/Bass/Sub + Δ vs album);
on/off toggles; Spectrum|Loudness|Both mode selector; references excluded from stats
(AC-CC-003); EC-CC-01/02.
Done: AC-CC-003..006.
Spec: CC-02.

### MM-T20 `viz` — Spectrum panel — L — deps: T13, T19
Scope: Always-on panel; per-track curve from spectrum artifact; album band-mean overlay;
reference overlays honoring view mode; track switch < 300 ms; trim-aware recompute hookup.
Done: AC-VZ-006, -007; EC-VZ-01.
Spec: VZ-03.

### MM-T21 `viz` — Palette system + dark/light — M — deps: T13
Scope: Token architecture (all colors data); 7 palettes × 2 modes; picker; persistence;
Color-blind contrast unit test (AC-VZ-009); disabled "Custom (Pro)" entry (D).
Done: AC-VZ-008, -009; EC-VZ-02, -03.
Spec: VZ-04.

### MM-T22 `viz` — Views customization + app zoom — S — deps: T11
Scope: Stat toggle menu for tracklist/details; Ctrl±/0 zoom 50–200 % persisted (OQ-20).
Done: AC-VZ-010, -011, -012.
Spec: VZ-05, VZ-06.

## Wave 3 — Workflow features

### MM-T23 `workflow` — Integrated player — M — deps: T11
Scope: Transport, seek/scrub, next/prev, volume, device default; playhead sync to waveform;
plays pair-primary.
Done: AC-WF-008; pause/seek state unit tests.
Spec: WF-03.

### MM-T24 `workflow` — Trim (handles + instant recompute + A/B) — L — deps: T14, T07
Scope: Draggable in/out handles; region recompute via T07 region path; tile/graph < 150 ms,
metrics < 300 ms targets; A/B per track; EC-WF-01..04; persistence.
Done: AC-WF-001, -002, -004.
Spec: WF-01.

### MM-T25 `workflow` — Album-wide trim shortcuts — S — deps: T24
Scope: OQ-16 semantics: apply current offsets to all tracks; clear-all; batch recompute with
progress.
Done: AC-WF-003.
Spec: WF-01.

### MM-T26 `workflow` — Spot markers + notes — M — deps: T23, T20
Scope: S-timestamp, spectrum-hover S-frequency, right-click placement, note editing, marker
list panel, overlays on waveform/spectrum; EC-WF-05.
Done: AC-WF-005, -006, -007.
Spec: WF-02.

### MM-T27 `workflow` — Mix suggestions — M — deps: T14, T15
Scope: Rule engine (OQ-26) over the resolved pipeline; dismissal/restore panels; persistence;
numbers in copy.
Done: AC-WF-010, -011.
Spec: WF-06.

### MM-T28 `workflow` — Spot Report export — M — deps: T15, T26, T27
Scope: Self-contained interactive HTML template (embedded JSON + vanilla-JS filters; zero network
refs enforced by test) + clipboard text report; alert counts excluding acks; filters by
alerts/notes; works with missing source files.
Done: AC-WF-008b, -008c, -008d; EC-WF-06.
Spec: WF-04.

### MM-T29 `workflow` — Recent albums + Add Tracks — M — deps: T08, T12, T09
Scope: Recent-10 list + relocate-on-missing; Add Tracks union with re-pairing and mixed-folder
re-prompt.
Done: AC-WF-009, -012.
Spec: WF-05, WF-07.

### MM-T30 `workflow` — History panel + run diff — M — deps: T08, T12
Scope: Run list (ts, counts), select-two diff table (Δ integrated/TP/LRA), missing-file notes;
history never reads quota (AC-WF-014 guard).
Done: AC-WF-013, -014.
Spec: WF-08.

### MM-T31 `workflow` — Post-quota readability + accounting rows — S — deps: T28, T30
Scope: CI import-graph guard hardening; accounting row completeness (AM §6); docs note for
future commercial pass; no UI.
Done: guard test green; accounting-row completeness audit on fixture runs; commercial-pass notes
left in the PR description (OQ-22 already recorded in the index).
Spec: AM-06 D-part, WF-08.

## Wave 4 — Hardening & release

### MM-T32 `app` — E2E suite on fixture albums — M — deps: T11, T15, T20, T28
Scope: componentID-harness suites across all ACs marked e2e — in-process JUCE `UnitTest` harness
driving the CommandRegistry and querying components by `ComponentID` (native app: no webview, no
Playwright — PLAN R-2; harness bootstrap ships in MM-T01); network-disabled job (AC-AM-026);
restart persistence matrix (acks, excludes, target, trims, zoom, palettes).
Done: all e2e ACs have green tests; CI gates on them.
Spec: cross-cutting.

### MM-T33 `app` — Windows packaging (update wiring DEFERRED) — M — deps: T32
Scope: Installer (MSIX or Inno per arch M9), icon/versioning, code-signing placeholder. v1 is
100% offline (arch non-goal): **auto-update wiring is DEFERRED** to the backlog (PLAN R-3) — no
updater code in v1; the AM-08 network posture stays closed (future license module only, D).
Versioned release artifacts in CI.
Done: installable build on CI (signing placeholder acceptable); offline smoke test passes
(AC-AM-026); clean install/uninstall on a second machine (manual); no updater present.
Spec: AM-08, NFR-4.

### MM-T34 `analysis` — Performance pass (hundreds of tracks) — M — deps: T10, T13
Scope: 200-track and 500-track perf runs in CI (relative budget + recorded numbers); worker-pool
tuning; memory guard NFR-3.
Done: AC-AM-004, AC-AM-024, AC-VZ-003 final numbers green.
Spec: NFR-1..3.

---

## Deferred backlog (cards NOT to create yet)

- Full history timeline graphs (WF-08, v2). Sequencing order view (WF-03, v2).
- Custom palette UI + tiering, free-track counters, packs, licensing (OQ-22, DEFERRED).
- macOS build + Cmd bindings (OQ-25, v2). Content-hash change detection (AM §1, v2 hardening).
- Live analyser spectrum while playing (WF-03, v2 polish). Report styling polish (WF-04, v2).
- Export/backup of project DB (OQ-24, v2).
- **Update channel wiring** — moved out of MM-T33 per PLAN R-3; v1 = 100% offline.

## AC → card coverage check (author-built; full AC ids for mechanical grep)

AM: AC-AM-001→T11 · AC-AM-002→T11 · AC-AM-003→T11 · AC-AM-004→T11,T34 · AC-AM-005→T02 ·
AC-AM-006→T02,T09 · AC-AM-007→T02,T04 · AC-AM-008→T09,T11 · AC-AM-009→T14 · AC-AM-010→T09 ·
AC-AM-011→T11 · AC-AM-012→T11 · AC-AM-013→T04 · AC-AM-014→T04 · AC-AM-015→T05 ·
AC-AM-016→T04 · AC-AM-017→T06 · AC-AM-018→T06 · AC-AM-019→T07,T04 · AC-AM-020→T12 ·
AC-AM-021→T12 · AC-AM-022→T08,T12 · AC-AM-023→T12 · AC-AM-024→T10,T34 · AC-AM-025→T10 ·
AC-AM-026→T32,T33 · AC-AM-027→T01
CC: AC-CC-001→T12 · AC-CC-002→T14,T15 · AC-CC-003→T19 · AC-CC-004→T19 · AC-CC-005→T19 ·
AC-CC-006→T19 · AC-CC-007→T17 · AC-CC-008→T17 · AC-CC-009→T12,T17 · AC-CC-010→T15 ·
AC-CC-011→T15 · AC-CC-012→T15 · AC-CC-013→T15 · AC-CC-014→T12 · AC-CC-015→T16 · AC-CC-016→T16
VZ: AC-VZ-001→T13 · AC-VZ-002→T13 · AC-VZ-003→T13,T34 · AC-VZ-004→T13 · AC-VZ-005→T14 ·
AC-VZ-006→T20 · AC-VZ-007→T20 · AC-VZ-008→T21 · AC-VZ-009→T21 · AC-VZ-010→T22 ·
AC-VZ-011→T22 · AC-VZ-012→T22
WF: AC-WF-001→T24 · AC-WF-002→T24 · AC-WF-003→T25 · AC-WF-004→T24 · AC-WF-005→T26 ·
AC-WF-006→T26 · AC-WF-007→T26 · AC-WF-008→T23 · AC-WF-008b→T28 · AC-WF-008c→T28 ·
AC-WF-008d→T28 · AC-WF-009→T29 · AC-WF-010→T27 · AC-WF-011→T27 · AC-WF-012→T29 ·
AC-WF-013→T30 · AC-WF-014→T30,T31

Every AC in the four specs maps to ≥ 1 card; every card cites ≥ 1 AC/EC. No orphan ACs.
(MM-T00 is a docs-only amendment card — no ACs by design; matrix ids above untouched by it.)
