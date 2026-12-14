# PLAN — MasterMultitracks MVP: milestone map, critical path, lanes, card manifest

Authority chain: `docs/OWNER-FEATURE-LIST.md` (intent, git 8f93167) → `docs/specs/*` (behavior, git 6039a8d)
→ `docs/architecture/*` (stack + structure, git f3d09c5) → **this file** (sequencing, lanes, gates, manifest).
Stack decision **reaffirmed unchanged**: JUCE 9.0.4 / C++20, MSVC + CMake, libebur128 vendored, SQLite
amalgamation, ffmpeg CLI as dev-only oracle (ADR-0001/0002/0003). This plan never contradicts it; open
gaps appear as blocking risks instead.

Companion docs: card source decomposition `docs/specs/TASK-PLAN.md` (MM-Txx ids preserved), behavior
ACs in the four spec files, container/CMake target map in `docs/architecture/02-analysis/system-architecture.md`,
milestone spine in `docs/architecture/01-summary/milestones-and-nongoals.md`.

---

## 1. Reconciliation register (spec ↔ architecture conflicts, resolved here)

| # | Conflict | Resolution (authority) |
|---|---|---|
| R-1 | TASK-PLAN assumes OQ-01 = Tauri 2/Rust/React. | **OQ-01 is answered by ADR-0001: JUCE 9.0.4/C++20.** TASK-PLAN itself states card boundaries survive an OQ-01 override; only MM-T01/T02 internals re-anchor (crate → C++ static lib, React view → JUCE component). All manifest entries below are the JUCE re-anchored versions. Card MM-T00 (docs-only) updates the TASK-PLAN/OQ-01 header so workers never see the stale premise. |
| R-2 | WORKER-DIRECTIVES + MM-T32 specify Playwright e2e (webview premise). | Native JUCE app has no webview. e2e = **JUCE `UnitTest`-based in-process harness** driving the command registry and querying components by `ComponentID` (`setComponentID`, pattern `<area>-<component>-<element>` = the testid convention's native form). Defined inside MM-T01 (CI stage) — harness bootstrap is part of the scaffold, suite in MM-T32. |
| R-3 | MM-T33 includes auto-update wiring ("only network path"); architecture non-goal says v1 = 100% offline, update checker is post-M9. | **Architecture wins** (it holds the stack/non-goals authority): MM-T33 = installer + icon/versioning + signing placeholder; **update wiring deferred** (stays an explicit deferred-backlog item). |
| R-4 | Spec OQ-23 default measures mono…5.1; arch non-goal #5 says v1 = mono/stereo, >2ch down-flagged (arch OQ-6). | **Architecture wins for v1 scope**: engine implements mono/stereo BS.1770-4 weights; >2ch files marked unsupported per failure-mode table. Owner decision batched (merged OQ-6/OQ-23); spec amendment rides MM-T00. |
| R-5 | MM-T20 (spectrum, spine M4) depends on MM-T19 (references, spine M7) in TASK-PLAN. | Dependency re-cut: **T20 deps T13 + T06** (spectrum artifact + album band means). Reference-overlay portion of AC-VZ-007 closes at M7 via T19b→T20 verification link. M4 DoD excludes reference overlays. |
| R-6 | M6 latency: arch spine says trim stats update "<100 ms"; spec OQ-15/T24 say tiles/graph <150 ms, metrics <300 ms. | **Spec numbers are the gate** (behavior authority); arch number treated as aspirational target recorded in T24 done-criteria. |
| R-7 | MM-SPEC handoff wants `AGENTS.md` at repo root; write was owner-gated. | Orchestrator TODO: owner approves AGENTS.md/CLAUDE.md promotion; until then every card body links `docs/specs/WORKER-DIRECTIVES.md` directly (done — see manifest `directives` note; workers load it). |

Open questions the pipeline **proceeds on recommended defaults** (never blocks a branch): arch OQ-1..OQ-10
≡ spec OQ-08 band edges (20–60–250–2k–6k–20k), spec OQ-07 PSR = TP − max S, OQ-10 thresholds
(±1.5 LU, −0.3 dBTP, 3 dB band drift), OQ-09 spread, OQ-14 tint mapping, OQ-16 trim-shortcut.
**Genuine owner decisions to batch (orchestrator):** PSR semantics (OQ-07), alert thresholds tuning
(OQ-10), multichannel policy (OQ-6/OQ-23 merged), JUCE license entitlement (arch OQ-5, gates external
release only), commercial tiering (OQ-22, deferred), macOS timing (OQ-25).

---

## 2. Repo layout & lane partition (4 concurrent workers, zero shared writes)

Container map from system-architecture.md; each directory = one CMake target owned by exactly **one
lane**. A card may write only inside its lane's directories (+ `docs/specs/` per SDD directive, additive
test files under its lane's `tests/` mirror). Need to touch another lane's directory → block with a
`hotspot:` comment; the owning lane implements.

```
CMakeLists.txt, CMakePresets.json, .github/ (CI)      owner: STO   (frozen after M0 except STO)
third_party/ (JUCE FetchContent, libebur128, sqlite3)  owner: STO
src/app/            shell main, CommandRegistry,      owner: UI    (built by STO in MM-T01, ownership
                    PanelSlot extension points                   transfers to UI lane after M0)
src/decoder/                                           owner: ENG
src/engine/{loudness,spectral,waveform,pipeline}/      owner: ENG
src/store/          schema, DAO, migrations,           owner: STO
                    cache-key, series BLOB codecs
src/scan/           scanner, pairing, refresh svc     owner: STO
src/albummodel/  src/alertengine/  src/report/         owner: CTX
src/ui/compare/     chips/alerts panel/ref cards/      owner: CTX
                    target editor/suggestions/history
src/ui/{shell,tracklist,details,spectrum,spots,        owner: UI
        trim,palette}/     src/player/
fixtures/, tools/oracle/                               owner: QA (additive via QA cards; others RO)
tests/engine/  tests/store/  tests/compare/  tests/ui/ owner: respective lane
tests/e2e/                                             owner: QA
```

- **Extension points (MM-T01 ships these, load-bearing):** `mm::ui::CommandRegistry` + panel slots —
  feature lanes register commands/panels via static registrars **in their own targets**; nobody edits
  `src/app` after M0. This is what makes cross-surface features (report export, recents, chips) lane-safe.
  If it proves insufficient in M1, that is an architecture gap → block with `ORCHESTRATOR-ROUTED` note.
- **Hot files, frozen rules:** root `CMakeLists.txt` (STO only), `fixtures/` + oracle JSON (QA only,
  additive), DB schema/migrations (STO only — schema v1 from storage-schema.md is complete for ALL
  features including spots/acks/exclusions, so later cards only add DAO methods via T08's published API).
- **Engine purity guard** (import-graph CI check) enforces ENG→no-UI/DB/network and history/report→no
  quota, per WORKER-DIRECTIVES — the lane boundaries are the same boundaries the guard tests.

Lane → assignee profile (all verified to exist on this board; one assignee per lane keeps lane
discipline; cap 4 concurrent workers — QA slots in during windows where a lane is idle):

| Lane | Profile | Default for |
|---|---|---|
| ENG (engine + decoder) | `backend-engineer` | measurement core, decode, pipeline, perf |
| STO (storage + scan + infra) | `platform-engineer` | scaffold/CI, store, scanner, packaging, guards |
| CTX (context/compare/report) | `spec-driven-development` | aggregates, alerts, refs, suggestions, report, history |
| UI (shell + all views + player) | `ux-designer` | tracklist, panes, spectrum, player, trim, spots, palette |
| QA (harness + e2e) | `qa-engineer` | fixtures/oracle corpus, e2e suite |

If the orchestrator judges a persona unfit for implementation, remap the lane to another generalist
profile — **the partition, not the persona, prevents collisions.**

---

## 3. Milestones M0–M9 (spine from architecture; DoD = demo gate)

Sizes use TASK-PLAN units: S ≤1d, M ≤3d, L ≤1w (single-owner pace). Card ids = MM-Txx (splits marked a/b).

| M | Cards | Definition of done (gate) |
|---|---|---|
| **M0** Bootstrap+oracle | T00, T01, T03 | App window opens, plays nothing, prints LUFS of one file within oracle tolerance (±0.1 LU / ±0.1 dBTP vs `ffmpeg -af ebur128` JSON); golden corpus ≈10 files checked in (incl. R128 conformance file, loud/quiet 12-track fixture album, mixed-format + mismatch-stem fixtures); CI green (build/unit/golden/e2e-stages, purity guard fails a probe PR, commitlint live); CommandRegistry+PanelSlots exist; harness drives the window by componentID. |
| **M1** Core scan & measure | T02, T04, T05, T06, T07, T08, T09, T10 | 50-track album scans **< 2 min**; second Refresh re-measures **0 files**; all bundles golden-tested vs oracle JSON at tolerances (never widen a tolerance); SQLite schema v1 = storage-schema.md DDL verbatim incl. spots/acks/exclusions/settings + per-run accounting rows; pairing rules EC-AM-01..04 unit-green; >2ch files marked unsupported (R-4). |
| **M2** Tracklist+context | T11, T12, T13, T14, T17 | Drop the 12-track fixture → 12 rows live-streamed; tint ordering blue/green/amber correct **at a glance** vs known targets; sortable all stat columns; album mean/spread exact (AC-CC-001/-014); click mean → custom target re-tints/re-chips **without re-analysis** (AC-CC-007); Details pane with Gain offset (AC-CC-002). |
| **M3** **DOGFOOD LINE** | T15a, T15b, T16 | **On this machine (SOUNDWAVE, Windows 11):** owner launches the build, scans a real album folder, sees tinted waveforms + Loud/Quiet/Clip chips, clicks a colored Gain value to acknowledge a deliberate outlier (dimmed entry, undo restores), flips exclusion A/B and every stat/tint/chip flips instantly (AC-CC-010..016, EC-CC-03..08). Candidate real folders probed on 2026-12-02: `C:\Users\ngrod\Music\PioneerDJ\Demo Tracks` (MP3 pair), `C:\Users\ngrod\Music` root (WAV), `C:\Users\ngrod\Music\rekordbox\...` (WAV kits); **owner designates a real ≥8-track album** for sign-off — folder pick works on real paths with non-ASCII names (`Montèr - No Good Amapiano w Tera Kòrá.wav` is the probe case). Sign-off is a `manual` AC; gate recorded on the M3 cards. |
| **M4** Spectrum+5-band | T20 (+T34 may start) | Always-on spectrum renders per track from stored artifact <300 ms switch (AC-VZ-006); album band-mean overlay; band values match python-oracle spot check (AC-AM-017/-018); reference overlays **excluded from M4 gate** (R-5). |
| **M5** Player+spots | T23, T26 | Mark–listen–annotate loop on one track (AC-WF-008, -005..007): S marks playhead, hover-spectrum+S marks frequency, right-click places, notes editable, overlays on waveform/spectrum, pair-primary playback. |
| **M6** Trim | T24, T25 | Trim a 3-min track: tiles/graph <150 ms, metrics <300 ms (AC-WF-001/-002, spec numbers per R-6), re-gating from stored 100 ms grids — **0 re-decodes** (ADR-0003); per-track A/B trim flips readings (AC-WF-004); album-wide shortcut + clear-all (AC-WF-003). |
| **M7** References+history+grow | T19a, T19b, T29a, T29b, T30 | Re-master comparison story: ref folder never changes album stats bit-identically (AC-CC-003), Δ cards + Spectrum|Loudness|Both selector (AC-CC-004/-005, VZ-007 closes via T20 link), toggles (AC-CC-006); Add Tracks union with re-pairing (AC-WF-012); recents 10 + relocate (AC-WF-009); run history + two-run diff (AC-WF-013/-014). |
| **M8** Reports+polish | T18, T21, T22, T27a, T27b, T28, T31 | Full owner feature-list walkthrough except deferred items: self-contained interactive HTML report + text report, zero network refs enforced by test, works with missing source files (AC-WF-008b/c/d, EC-WF-06); suggestions w/ dismiss-restore (AC-WF-010/-011); 7 palettes × dark/light + color-blind contrast test (AC-VZ-008/-009); zoom/views persist (AC-VZ-010..012); relocate/pair badges (OQ-02); accounting-row audit + guards (AC-WF-014). |
| **M9** Hardening+release | T32, T34, T33 | e2e suite green in CI incl. network-disabled analyze job (AC-AM-026) + restart-persistence matrix; 200/500-track perf numbers recorded vs budget + memory guard (AC-AM-004, AC-AM-024, AC-VZ-003); installable build with icon/version + signing **placeholder** (update wiring deferred per R-3); clean install/uninstall on a second Windows machine (manual). External-release go/no-go gated on JUCE entitlement (risk B-1). |

Deferred backlog (no cards until owner decision): full history timeline graphs, sequencing-order view,
custom palette UI + tiering, free-track counters/packs/licensing (OQ-22), macOS + Cmd bindings (OQ-25),
content-hash change detection, live analyser while playing, report styling polish, DB export/backup (OQ-24),
**update channel wiring** (moved out of T33 per R-3).

---

## 4. Critical path & schedule hypothesis

Chain (effort days, single-owner pace; **verified mechanically against the §5 manifest** —
longest-path DP over the dependency graph, same script as the AC check):

```
T00(1) T01(5) T02(3) T04(5) T07(3) T10(3) T11(3) T13(5) T15b(3)      = 31 d  →  DOGFOOD (M3)
   (T03(3) parallel to T02; T05(3), T06(3) feed T07 off-CP)
post-M3: … → T20(5) → T26(3) → T28(3) → T32(3) → T33(3)              = 45 d  →  v1
```

- **Total effort = 107 d** across 39 cards; **critical path = 45 d** (T00→T01→T02→T04→T07→T10→
  T11→T13→T20→T26→T28→T32→T33). The M7 references chain (T14→T19a→T19b) is **off** the critical
  path thanks to the R-5 dependency re-cut and T19a's S size. Parallel lanes do **not** shorten
  the critical path — they keep it saturated. Calendar hypothesis (5 working days/week):
  **dogfood ≈ 6 wks + 20 % project buffer ≈ 7.5 wks; v1 ≈ 9 wks + buffer ≈ 11 wks.** Buffer is
  project-level only, per first-principles; card sizes stay honest.
- **Lane loads (measured):** UI 37 d, ENG 23 d, STO 21 d, CTX 19 d, QA 6 d, docs 1 d. Un-rebalanced,
  UI would carry 43 d — close enough to 45 d CP to be a second binding constraint (any UI slip moves
  the CP). Rebalance applied in the manifest: T23 (player, JUCE audio) → ENG, T21 (palette token
  data + contrast test) → CTX, giving the UI lane 8 d of slack. If M3 sign-off lands late, cut by
  moving T22/T18 (S cards) right, not by shrinking T13 quality.
- Wave windows: M0–M3 ≈ 31 d is **CP-bound** (UI load in that window is only ~14 d — use the slack
  to pre-build T13 token prep and T20 render stubs). Post-M3 keep two cards queued per UI sub-area.
- Re-estimate after M1 and after M3 (orchestrator recalibrates remaining sizes from actual run times;
  the 50-track <2 min M1 gate is the first hard perf datapoint for the T34 budget).

Risk register (P=probability, I=impact, both H/M/L):

| ID | Risk | P | I | Mitigation | Contingency |
|---|---|---|---|---|---|
| B-1 | **JUCE license entitlement unresolved** (arch OQ-5) — gates any external release | M | H | Start entitlement check at M3 (dogfood = internal, non-gated); owner decision batched now | AGPLv3 path or Indie tier purchase; M9 ships unsigned internal-only build meanwhile |
| B-2 | **e2e harness gap**: no Playwright for native JUCE (R-2) — e2e-marked ACs have no substrate | M | M | Harness bootstrap inside T01 (componentID queries + command registry driving), not deferred to T32 | Fall back to in-process integration tests + manual M3/M8 sign-off matrices; T32 scope shrinks, coverage debt recorded |
| B-3 | JUCE MP3 decode too slow for <2 min / 50-track gate | M | M | decode-pool + incremental cache land same milestone; T34 perf probe may start after M3 | decoder facade (already isolated) hosts an alternative MP3 backend behind the same API — no card-boundary change |
| B-4 | Extension-point mechanism (registry/panel slots) insufficient → shell becomes hotspot | L | M | Designed into T01 done-criteria with a demo registration from a stub feature | Architecture gap: list as blocking risk, technical-architect amends container map before M2 |
| B-5 | Owner decisions (PSR, thresholds, multichannel) shift metric semantics late | M | M | Proceed on defaults per §1; metrics live behind `engine.*` with golden tests | Golden re-run + spec amendment in same branch (SDD directive 3); band edges already settings-driven |
| B-6 | Schema growth mid-M2..M8 forces migrations outside STO | L | M | Schema v1 (complete DDL incl. spots/acks/exclusions) lands at M1 (T08) | STO-only migration lane; feature cards block with `hotspot: store` instead of self-serving |
| B-7 | UI lane near-saturation (43 d un-rebalanced vs 45 d CP; UI cards T13/T20/T26/T28-adjacent sit on the CP itself) | M | M | §4 rebalance → UI 37 d (8 d slack); queue discipline per UI sub-area | Orchestrator lends a second UI-capable worker (lane dirs prevent collisions) or shifts T20 render internals to ENG |

---

## 5. Card-creation manifest (orchestrator executes; do not create cards before reading §4)

Create each entry as a kanban card: `title`, `assignee`, `parents=[deps]`, body = scope + done + AC ids +
link to `docs/PLAN.md` (this file) and `docs/specs/WORKER-DIRECTIVES.md`. Splits preserve TASK-PLAN AC
coverage: T15/T19/T27/T29 were split into service/UI halves **without reassigning any AC** (remap below).
Max 4 concurrent workers; one assignee per lane. Milestone gates are verified by the orchestrator at
M-completion (demo recorded in the last card's completion metadata).

AC remap for split cards: T15→T15a {AC-CC-010, EC-CC-03/04/05}, T15b {AC-CC-011, -012, -013};
T19→T19a {AC-CC-003 unit half, EC-CC-01/02}, T19b {AC-CC-003 e2e, -004, -005, -006};
T27→T27a {AC-WF-010 rules}, T27b {AC-WF-011, AC-WF-010 panel e2e};
T29→T29a {service, no AC alone}, T29b {AC-WF-009, -012}. All other cards keep TASK-PLAN's AC citations verbatim.

```yaml
- id: MM-T00   # new (plan-amendment, docs-only)
  title: "docs(specs): OQ-01 stack amendment — re-anchor TASK-PLAN/DIRECTIVES to JUCE"
  assignee: spec-driven-development
  lane: docs
  size: S
  milestone: M0
  deps: []
  scope: TASK-PLAN header + OQ-01 row → JUCE decision per ADR-0001; Playwright→componentID harness note (R-2); multichannel v1 scope per R-4; T33 update-wiring deferral per R-3.
  done: docs commit; no code; matrix AC ids untouched.

- id: MM-T01
  title: "feat(app): stack scaffold — JUCE app + CMake targets + CI + extension points + e2e harness bootstrap"
  assignee: platform-engineer
  lane: STO
  size: L
  milestone: M0
  deps: [MM-T00]
  scope: JUCE 9.0.4 FetchContent (clone equinox-dpeq CMake pattern), vendored libebur128 + sqlite3 amalgamation; per-lane CMake target skeletons per §2; CI (build/unit/golden/e2e stages, Windows runner, commitlint area prefixes, engine import-graph purity guard, network-disabled analyze stage); CommandRegistry+PanelSlot with one demo stub registration; componentID-based app-level test harness bootstrapped; threshold config file (OQ-10 defaults).
  done: AC-AM-027; window launches empty shell; CI green on empty suites; purity guard fails a deliberate probe PR; commitlint rejects bad message; stub panel appears without touching src/app.

- id: MM-T02
  title: "feat(analysis): decoder facade — WAV/AIFF/FLAC/MP3 → PCM+metadata, streaming windows"
  assignee: backend-engineer
  lane: ENG
  size: M
  milestone: M1
  deps: [MM-T01]
  scope: AudioFormatManager facade → f64/f32 PCM + duration + channels + rate; windowed streaming read API; structured error type (corrupt/unsupported/>2ch per R-4); never panics.
  done: AC-AM-005, AC-AM-006, AC-AM-007 (decode halves); corrupt fixture yields structured error.

- id: MM-T03
  title: "test(infra): golden fixture corpus + ffmpeg/pyloudnorm oracle harness"
  assignee: qa-engineer
  lane: QA
  size: M
  milestone: M0
  deps: [MM-T01]
  scope: ≈10 fixtures (R128 conformance file, sines 40Hz/1k/10k, pink noise, 0dBFS square, gated program, loud/quiet 12-track album fixture, mixed-format pairs + unpaired MP3, mismatch-stem EC-AM-01) + expected-values JSON from ffmpeg ebur128 (+pyloudnorm cross-check, python 3.14 present); tolerance table (±0.1 LU int/ST, ±0.5 LU LRA, ±0.1 dBTP); reproducible generator script.
  done: harness runs in CI; fixtures + JSON committed; golden ACs assert only against this corpus.

- id: MM-T04
  title: "feat(analysis): BS.1770-4 loudness — integrated, LRA, ST series (libebur128)"
  assignee: backend-engineer
  lane: ENG
  size: L
  milestone: M1
  deps: [MM-T02, MM-T03]
  scope: K-weighting, gating, integrated, LRA, momentary/ST 3s/100ms grid (OQ-06); mono+stereo weights (>2ch unsupported per R-4); −99.9 silence floor (EC-WF-02).
  done: AC-AM-013, AC-AM-014, AC-AM-016, AC-AM-019, AC-AM-007 green vs oracle.

- id: MM-T05
  title: "feat(analysis): true peak (4× oversampled) + per-window TP for clip accents"
  assignee: backend-engineer
  lane: ENG
  size: M
  milestone: M1
  deps: [MM-T02, MM-T03]
  done: AC-AM-015; square fixture ≥ +0.1 dBTP.

- id: MM-T06
  title: "feat(analysis): 5-band tonal balance + PSR + log-spaced spectrum artifact"
  assignee: backend-engineer
  lane: ENG
  size: M
  milestone: M1
  deps: [MM-T02, MM-T03]
  scope: zero-phase band filters, edges from settings (defaults OQ-08/20-60-250-2k-6k-20k); band RMS; PSR = TP − maxS (OQ-07 default); STFT 8192 Hann hop 100 ms quantized spectrum frames (display substrate, ADR-0003).
  done: AC-AM-017, AC-AM-018; artifact deterministic (re-run byte-identical).

- id: MM-T07
  title: "feat(analysis): analyze_track() orchestration + MeasurementBundle contract (region-parameterized)"
  assignee: backend-engineer
  lane: ENG
  size: M
  milestone: M1
  deps: [MM-T04, MM-T05, MM-T06]
  scope: pure file→bundle call; serialization contract for store; trim-region param reuses same path (TRIMMED_FROM_SERIES re-gate per ADR-0003).
  done: bundle golden across all fixtures; region re-measure == golden of hand-cut fixture (AC-WF-001 substrate); determinism AC-AM-019.

- id: MM-T08
  title: "feat(app): SQLite store — schema v1 DDL, DAO repository API, migrations, series BLOB codecs"
  assignee: platform-engineer
  lane: STO
  size: M
  milestone: M1
  deps: [MM-T01]
  scope: storage-schema.md DDL verbatim (albums, tracks+variants, runs, append-only measurements, series BLOBs, spots, acks, exclusions, settings, accounting rows); WAL, single-writer; cache key (size,mtime_ns)→content-hash tie-break; relocate-root DAO ready for T18.
  done: CRUD round-trip + migration up/down tests; AC-AM-022 substrate; accounting row per run.

- id: MM-T09
  title: "feat(analysis): folder scanner, WAV+MP3 pairing, mixed-format detection"
  assignee: platform-engineer
  lane: STO
  size: M
  milestone: M1
  deps: [MM-T02, MM-T08]
  scope: enumerate + filter; pairing rules OQ-03 + EC-AM-01..04 (note: pairing implemented in src/scan per lane map; arch container placement is the logic view, behavior per spec); recursive discography (AC-AM-003); mixed-folder prompt payload (OQ-05); ignore/failed report.
  done: AC-AM-006, AC-AM-008, AC-AM-010; EC unit-green.

- id: MM-T10
  title: "feat(analysis): incremental Refresh service — change diff, reuse, missing, queue"
  assignee: platform-engineer
  lane: STO
  size: M
  milestone: M1
  deps: [MM-T07, MM-T08]
  done: AC-AM-024, AC-AM-025 on small fixture (warm refresh 0 re-measures); EC-AM-07, EC-AM-10 units.

- id: MM-T11
  title: "feat(app): shell + drop/pick → scan → live tracklist; mixed-folder modal; failed sections"
  assignee: ux-designer
  lane: UI
  size: M
  milestone: M2
  deps: [MM-T09, MM-T10, MM-T08]
  done: AC-AM-001, AC-AM-002, AC-AM-003, AC-AM-004 (provisional), AC-AM-011, AC-AM-012; e2e "drop fixture folder → 12 rows".

- id: MM-T12
  title: "feat(compare): stats/target engine — album avg, spread, band means, custom target, resolution pipeline"
  assignee: spec-driven-development
  lane: CTX
  size: M
  milestone: M2
  deps: [MM-T08, MM-T10]
  scope: live aggregates over included set; OQ-13 validation; exclusion A/B resolution; single pipeline target→included→active trim (EC-WF-04).
  done: AC-CC-001, AC-CC-014, AC-CC-009 validation unit; AC-AM-020, AC-AM-021, AC-AM-022, AC-AM-023 (album-level metrics vs oracle); pipeline-resolution unit matrix.

- id: MM-T13
  title: "feat(viz): sortable virtualized tracklist + tinted waveforms from stored series"
  assignee: ux-designer
  lane: UI
  size: L
  milestone: M2
  deps: [MM-T11, MM-T12, MM-T07]
  scope: tile tint from ST series vs target (OQ-14 family mapping via tokens); re-tint on target/AB/trim/palette <500 ms visible rows; sort persistence.
  done: AC-VZ-001, AC-VZ-002, AC-VZ-003 (provisional; final T34), AC-VZ-004.

- id: MM-T14
  title: "feat(viz): Track Details pane — stats block, pair toggle, slots for trim/spots/refs/suggestions"
  assignee: ux-designer
  lane: UI
  size: M
  milestone: M2
  deps: [MM-T13]
  done: AC-VZ-005 (Details side), AC-AM-009, AC-CC-002; empty slots registered, not built.

- id: MM-T15a
  title: "feat(compare): alert engine — thresholds config, chips/colored-values computation, acks, counts API"
  assignee: spec-driven-development
  lane: CTX
  size: M
  milestone: M3
  deps: [MM-T12]
  done: AC-CC-010 unit (fixture album produces exactly predicted chip set); EC-CC-03/04/05; ack persistence via T08 DAO; alert counts API for reports.

- id: MM-T15b
  title: "feat(viz): alert chips on rows + click filter (OR) + colored values + acknowledge/undo UI"
  assignee: ux-designer
  lane: UI
  size: M
  milestone: M3
  deps: [MM-T13, MM-T15a]
  done: AC-CC-011, AC-CC-012, AC-CC-013 e2e (componentID harness); dimmed alerts-panel entry; manual dogfood sign-off recorded (see M3 gate §3).

- id: MM-T16
  title: "feat(viz): exclusion toggle + A/B switch (marks in both states, blocked state)"
  assignee: ux-designer
  lane: UI
  size: S
  milestone: M3
  deps: [MM-T12, MM-T13]
  done: AC-CC-015, AC-CC-016 e2e; EC-CC-06..08.

- id: MM-T17
  title: "feat(viz): custom target inline editor (click album average) + reset"
  assignee: ux-designer
  lane: UI
  size: S
  milestone: M2
  deps: [MM-T11, MM-T12]
  done: AC-CC-007, AC-CC-008, AC-CC-009 (validation logic from T12).

- id: MM-T18
  title: "feat(viz): mixed-format pair badges, skipped/failed lists, relocate-folder prompt"
  assignee: ux-designer
  lane: UI
  size: S
  milestone: M8
  deps: [MM-T11, MM-T08]
  done: pair badge e2e; relocate round-trip preserves tracks (T08 DAO).

- id: MM-T19a
  title: "feat(compare): reference track/album service — side list, measure refs, never in stats"
  assignee: spec-driven-development
  lane: CTX
  size: S
  milestone: M7
  deps: [MM-T08, MM-T10, MM-T12]
  done: AC-CC-003 unit half (stats bit-identical), EC-CC-01/02.

- id: MM-T19b
  title: "feat(viz): reference cards (Δ loudness/PSR/bass/sub) + on/off toggles + view-mode selector"
  assignee: ux-designer
  lane: UI
  size: M
  milestone: M7
  deps: [MM-T14, MM-T19a, MM-T20]
  done: AC-CC-003 e2e, AC-CC-004, AC-CC-005, AC-CC-006; spectrum overlay closes AC-VZ-007 T20 link.

- id: MM-T20
  title: "feat(viz): always-on spectrum panel — per-track curve + album band-mean overlay"
  assignee: ux-designer
  lane: UI
  size: L
  milestone: M4
  deps: [MM-T13, MM-T06, MM-T12]   # R-5 re-cut; reference overlay lands via T19b at M7
  done: AC-VZ-006, EC-VZ-01; switch <300 ms; trim-aware hookup (recompute via T07 region path).

- id: MM-T21
  title: "feat(viz): palette system — token architecture, 7 palettes × dark/light, picker, contrast test"
  assignee: spec-driven-development
  lane: CTX                       # moved from UI §4 rebalance (token data + contrast test)
  size: M
  milestone: M8
  deps: [MM-T13]
  done: AC-VZ-008, AC-VZ-009; EC-VZ-02/03; disabled Custom (Pro) entry; picker UI registered via panel slot.

- id: MM-T22
  title: "feat(viz): view column toggles + app zoom 50–200 % persisted"
  assignee: ux-designer
  lane: UI
  size: S
  milestone: M8
  deps: [MM-T11]
  done: AC-VZ-010, AC-VZ-011, AC-VZ-012.

- id: MM-T23
  title: "feat(workflow): integrated player — transport, seek, device, playhead observable"
  assignee: backend-engineer
  lane: ENG                       # moved from UI §4 rebalance (JUCE audio-device work); owns src/player
  size: M
  milestone: M5
  deps: [MM-T11, MM-T13]
  done: AC-WF-008; pause/seek state unit tests; pair-primary playback; transport bar panel registered via panel slot (UI consumes playhead observable).

- id: MM-T24
  title: "feat(workflow): trim handles + instant recompute from series + A/B"
  assignee: ux-designer
  lane: UI
  size: L
  milestone: M6
  deps: [MM-T14, MM-T07]
  done: AC-WF-001, AC-WF-002, AC-WF-004; tiles <150 ms / metrics <300 ms (R-6); EC-WF-01..04; persistence.

- id: MM-T25
  title: "feat(workflow): album-wide trim shortcuts (apply offsets, clear-all, batch progress)"
  assignee: ux-designer
  lane: UI
  size: S
  milestone: M6
  deps: [MM-T24]
  done: AC-WF-003 (OQ-16 semantics).

- id: MM-T26
  title: "feat(workflow): spot markers — S timestamp, hover-spectrum frequency, right-click, notes, list panel"
  assignee: ux-designer
  lane: UI
  size: M
  milestone: M5
  deps: [MM-T23, MM-T20]
  done: AC-WF-005, AC-WF-006, AC-WF-007; EC-WF-05; overlays on waveform/spectrum; rows persisted via T08 schema.

- id: MM-T27a
  title: "feat(workflow): mix-suggestions rule engine over resolved pipeline"
  assignee: spec-driven-development
  lane: CTX
  size: M
  milestone: M8
  deps: [MM-T12, MM-T15a]
  done: AC-WF-010 rules unit (OQ-26 fixed rule set, numbers in copy).

- id: MM-T27b
  title: "feat(viz): suggestions panel + dismissal/restore persistence"
  assignee: ux-designer
  lane: UI
  size: S
  milestone: M8
  deps: [MM-T14, MM-T27a]
  done: AC-WF-011; AC-WF-010 panel e2e.

- id: MM-T28
  title: "feat(workflow): Spot Report — self-contained interactive HTML + text report"
  assignee: spec-driven-development
  lane: CTX
  size: M
  milestone: M8
  deps: [MM-T15b, MM-T26, MM-T27b]
  scope: embedded JSON + vanilla-JS filters, zero network refs (test-enforced); counts exclude acks; filters by alerts/notes; works offline-with-missing-sources.
  done: AC-WF-008b, AC-WF-008c, AC-WF-008d; EC-WF-06; export command registered via CommandRegistry (no src/app edit).

- id: MM-T29a
  title: "feat(workflow): recent-albums service + Add Tracks union/re-pairing"
  assignee: platform-engineer
  lane: STO
  size: M
  milestone: M7
  deps: [MM-T08, MM-T09, MM-T12]
  done: service unit tests (recent-10, relocate-on-missing hooks; union with mixed-folder re-prompt payload).

- id: MM-T29b
  title: "feat(viz): recent albums panel + Add Tracks flow wiring"
  assignee: ux-designer
  lane: UI
  size: S
  milestone: M7
  deps: [MM-T11, MM-T29a]
  done: AC-WF-009, AC-WF-012 e2e; panel registered via panel slot.

- id: MM-T30
  title: "feat(compare): run history + two-run diff panel"
  assignee: spec-driven-development
  lane: CTX
  size: M
  milestone: M7
  deps: [MM-T08, MM-T12]
  done: AC-WF-013, AC-WF-014 (history never reads quota — import guard); panel in src/ui/compare via slot.

- id: MM-T31
  title: "chore(infra): import-guard hardening + accounting-row completeness audit"
  assignee: platform-engineer
  lane: STO
  size: S
  milestone: M8
  deps: [MM-T28, MM-T30]
  done: AC-WF-014 guard green; audit on fixture runs (AM §6); commercial-pass notes in PR description (OQ-22 stays deferred).

- id: MM-T32
  title: "test(e2e): full e2e suite on fixture albums + restart-persistence matrix"
  assignee: qa-engineer
  lane: QA
  size: M
  milestone: M9
  deps: [MM-T11, MM-T15b, MM-T20, MM-T28]
  done: every e2e-marked AC green in CI (componentID harness per R-2); network-disabled analyze job (AC-AM-026); restart matrix (acks, excludes, target, trims, zoom, palettes).

- id: MM-T33
  title: "feat(infra): Windows installer + icon/versioning + signing placeholder (update wiring DEFERRED)"
  assignee: platform-engineer
  lane: STO
  size: M
  milestone: M9
  deps: [MM-T32]
  done: installable build in CI (MSIX or Inno per arch M9); offline smoke test passes (AC-AM-026); clean install/uninstall on second machine (manual); per R-3 no updater in v1.

- id: MM-T34
  title: "perf(analysis): 200/500-track perf pass + worker-pool tuning + memory guard"
  assignee: backend-engineer
  lane: ENG
  size: M
  milestone: M9        # may START any time after M3; closes the M9 perf gate
  deps: [MM-T10, MM-T13]
  done: AC-AM-004, AC-AM-024, AC-VZ-003 final numbers green vs recorded budget in CI; NFR-1..3.
```

---

## 6. Orchestrator run notes

1. Create cards with `parents=[deps]` exactly as listed (auto-promotion handles waves); do not create
   deferred-backlog cards. 39 cards total (34 TASK-PLAN + T00 + 4 split-halves net +0).
2. Enforce one-card-per-lane-owner concurrency (≤4 workers); QA slots into M0 and M9 windows.
3. Every card body carries: this PLAN.md link, WORKER-DIRECTIVES.md link, its spec file, AC ids.
   Commit prefix per directive (`feat(analysis)` etc.).
4. Milestone gates (§3) are demoed on this machine and recorded by the orchestrator in the gate
   cards' completion metadata; M3 sign-off is `manual` (owner) — schedule it as a human checkpoint.
5. AC coverage: 72 ACs → manifest (verified mechanically: identical AC set vs TASK-PLAN matrix, zero
   orphans). The critical path (45 d), dogfood chain (31 d), and lane loads in §4 were computed from
   this manifest by longest-path DP — if a card's size/deps/lane change, re-run the check, don't
   hand-edit §4. If a card's AC moves, update this file in the same commit.
6. First re-plan trigger: any milestone gate missed, B-1 entitlement answer, or a genuine owner
   decision from §1 landing with a non-default answer.

## SOURCES

- `docs/specs/TASK-PLAN.md` (git 6039a8d) — 34-card decomposition, deps, AC matrix (this plan re-anchors
  and splits; splits documented in §5).
- `docs/architecture/01-summary/milestones-and-nongoals.md`, `02-analysis/system-architecture.md`,
  `02-analysis/storage-schema.md` (git f3d09c5) — spine M0–M9, container→CMake lane map, schema v1.
- `docs/specs/00-index.md` + four spec files (git 6039a8d) — AC/EC/OQ ids used in done-criteria.
- Machine probe 2026-12-02 (`docs/architecture/03-dossiers/toolchain-probe.md` + live probe this run):
  VS2022/MSVC 14.35/CMake 4.4.4/ffmpeg 8.0.1 present; audio under `C:\Users\ngrod\Music` for dogfood.
- `hermes profile list` 2026-12-02 — assignee profiles verified: backend-engineer, platform-engineer,
  spec-driven-development, ux-designer, qa-engineer.
