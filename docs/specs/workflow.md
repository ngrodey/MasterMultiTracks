# Spec: Workflow (`WF`)

Source intent: `docs/OWNER-FEATURE-LIST.md` § "Workflow" + § "Reference product facts".
Priority marks: **M** = MVP, **2** = v2, **D** = DEFERRED.

## 1. Normative definitions

- **Trim**: per-track in/out offsets (seconds from start, seconds from end) applied to *all
  measurements and readings* of that track without touching the source file. "Instant" =
  interactive latency target: tile/graph re-render < 150 ms; full metric recompute
  (integrated/LRA/TP/bands over region) < 300 ms for a 10-min track using cached ST series +
  region-scoped decode (OQ-15).
- **Trim A/B**: two-state control per track and (as a global preference) per album: **A** =
  trimmed readings shown, **B** = full-version readings. Toggle is display-level; both metric
  sets are stored.
- **Spot marker**: per-track annotation — timestamp marker, frequency marker (frequency + the
  timestamp when placed), each with an optional note.
- **Analysis run snapshot**: full per-track metric set per run (AM-REQ-06) — the basis for history.

## 2. User stories

- **US-WF-1**: As an engineer, I drag waveform handles to skip a 20-second intro and the readings
  update instantly — no re-export, no re-analyze loop.
- **US-WF-2**: As a listener, I press S while playing to mark spots, add notes, and later export
  a Spot Report to send to the artist.
- **US-WF-3**: As a reviewer, I want per-track Mix Suggestions I can dismiss (and restore).
- **US-WF-4**: As a returning user, I see my Recent Albums, and I can grow an open analysis by
  adding tracks from another folder.
- **US-WF-5**: As a catalog watcher, I track how levels changed across re-masters in full
  history — and history/reports stay readable even when my free track quota is exhausted.

## 3. Requirements & acceptance criteria

### REQ-WF-01 Trim (M) — edge-case spec
- Waveform in Track Details (and a compact trim affordance on rows via row menu) shows draggable
  in/out handles. Dragging updates readings live (throttled recompute).
- Trim re-defines the measurement region: integrated/LRA/Max S/PSR/bands/TP computed over
  [in, duration−out] exactly as if the file were cut there (R 128 gating over the region).
- Trim A/B (owner-stated): toggle shows trimmed vs full readings everywhere for that track —
  tint, stats, chips/alerts recompute for the active version; alert acknowledgement is keyed to
  (track, alert-type) and applies to the currently active readings.
- **Trim across an album** (owner-stated, OQ-16): keyboard shortcut applies the current track's
  in/out offsets (absolute seconds from start / from end) to every track in the album; a second
  press (or menu) clears all trims.
- Persistence: trims stored per track in the project; survive restart and Refresh Analysis
  (applied to the re-measured file unless file shortened below trim bounds).
- EC-WF-01: Trim leaves < 3 s of audio → block with inline message; trim handles clamp.
- EC-WF-02: Trim region entirely silent → integrated reads −99.9 LUFS floor "silence"
  representation; Clip alert impossible; UI shows "silence" not NaN.
- EC-WF-03: Refresh Analysis detects file shortened such that trim out-bounds exceeds duration
  → trim re-clamped, track flagged "trim adjusted".
- EC-WF-04: Trim A/B + exclusion + custom target interact: alerts/tints always derive from the
  single resolved pipeline (target → included set → active trim version). No stale combinations.
- AC-WF-001: Dragging trim in-handle on a 5-min fixture recomputes integrated/TP within 300 ms
  and the value equals the golden measurement of the manually-cut fixture (±0.1 LU / ±0.1 dB). — golden + perf
- AC-WF-002: A/B flip switches displayed readings between trimmed and full sets; both visible in
  Details diff strip. — e2e
- AC-WF-003: Album-wide trim shortcut sets the same offsets on all 12 tracks of a fixture album;
  stats/alerts update. — e2e
- AC-WF-004: Trim persists across restart; a re-analysis preserves it (EC-WF-03 rules). — e2e

### REQ-WF-02 Spot Markers (M) — owner-stated placement methods
- Press **S** while playing → marker at playback position (timestamp type).
- Hover the spectrum + **S** → frequency marker at hovered frequency, stamped with current time.
- Right-click on waveform or spectrum → context "Add marker here" (timestamp/frequency per
  target surface).
- Notes: text attached to a marker (one note per marker, editable, 2 000 chars cap).
- Markers list panel per track; jump-to on click; markers render on waveform/spectrum overlays.
- EC-WF-05: S with player stopped and no selection → marker at 0 s; second press within 250 ms
  on same spot updates rather than duplicating.
- AC-WF-005: Playing at ~t and pressing S creates a timestamp marker at the current position
  (±0.15 s). — e2e
- AC-WF-006: Hovering 1 kHz on the spectrum and pressing S creates a frequency marker ≈1 kHz
  (±10 %) carrying current time. — e2e
- AC-WF-007: Right-click menu places markers on both surfaces; a note saved on a marker appears
  in its tooltip and in exports. — e2e

### REQ-WF-03 Integrated player (M)
- Transport: play/pause/stop, seek by click/scrub on waveform, next/prev track, volume. Plays the
  primary member of a pair; device selection from system default.
- Playhead syncs with waveform/spectrum (spectrum shows live analyser while playing — v2 polish
  allowed for live-vs-file curve).
- Sequencing aid: drag rows to reorder a "sequencing view" — **2** (order view); MVP keeps disk
  order + sorts.
- AC-WF-008: Double-clicking a row plays that track; playhead moves with timecode; seeking jumps
  audibly and moves the playhead. — e2e (audio output not assertable in CI; playhead/state is)

### REQ-WF-04 Spot Report export (M)
- Two outputs (OQ-021): (a) standalone **self-contained interactive HTML** — embedded data,
  client-side filter by alerts/notes, zero network references; (b) **clipboard plain-text**
  (markdown-ish) for notes/chat paste.
- Content: album identity + Target + average/spread; per-track table of active readings (trimmed
  vs full labeled); alert counts (excluding acknowledged); markers with notes; mix suggestions
  (non-dismissed).
- Filterable by alerts/notes per owner text; report generation must work even if source files are
  missing/renamed (uses stored snapshots — ties to REQ-WF-08).
- EC-WF-06: Album with zero alerts/notes still exports (counts = 0; "no alerts" section).
- AC-WF-008b: Export of a fixture album produces a .html that opens in a browser with working
  filter controls (e2e harness inspects the exported file: embedded data, filter controls, row
  counts — componentID harness era, no Playwright, PLAN R-2). — e2e
- AC-WF-008c: "Copy report" puts the text report on clipboard containing exact alert counts. — component (clipboard read)
- AC-WF-008d: Acknowledged alerts are excluded from report alert counts. — unit

### REQ-WF-05 Add Tracks to an open analysis (M)
- "Add Tracks" picks a folder or files; they join the current album's comparison set
  (grow across folders; album identity keeps its original root, OQ-02).
- Pairing re-runs for new stems only (EC-AM-03); mixed-format prompt re-applies to the union
  (AM-REQ-04).
- AC-WF-009: Adding a second folder's tracks updates tracklist, average/spread, alerts; original
  tracks' measurements unchanged (bit-identical). — e2e + unit

### REQ-WF-06 Mix Suggestions (M)
- Deterministic rules per track (OQ-26), shown in Details and included in reports:
  Gain offset beyond Loud/Quiet threshold → level suggestion; Clip → limiter/TP suggestion;
  Bass/Sub band drift → EQ suggestion; LRA outlier (> album LRA mean + 4 LU) → dynamics
  suggestion. Copy includes the concrete numbers (e.g., "−2.4 LU vs album average").
- Dismissible per (track, rule) and **restorable** (suggestions panel "dismissed" list).
- Suggestions recompute with Target/trim/exclusion changes; dismissal persists.
- AC-WF-010: Fixture produces the expected rule-triggered suggestion set at Target = average. — unit
- AC-WF-011: Dismissing removes the suggestion from track/report; "Restore" brings it back;
  state persists across restart. — e2e

### REQ-WF-07 Recent Albums (M)
- Last 10 distinct albums opened, app-wide (owner-stated count); click re-opens
  (relocate prompt if path missing, OQ-02).
- AC-WF-012: Opening 12 albums lists the latest 10 in reverse order; the 11th-oldest dropped. — unit + e2e

### REQ-WF-08 Full history & post-quota readability (M core / D quota) — DEFERRED marker
- History core (M): every run appends a snapshot (EC list in AM spec); a history panel lists
  runs (timestamp, file-count, Δsummary) and any two runs diff per-track Δintegrated/ΔTP/ΔLRA
  (re-master tracking). Reports and history stay fully readable regardless of any future quota.
- Full-history timeline UI (graphs across many runs) is **2**; the run-list + two-run diff is **M**.
- Free-quota gating itself is **D** (OQ-22): the rule "reports/history stay readable after free
  tracks run out" is recorded as a *hard architectural invariant*: history/report/compare views
  never read a quota flag.
- AC-WF-013: After two runs with one changed file, the diff view shows Δ for that file only,
  0.00 for others. — e2e
- AC-WF-014: CI-check: no history/report module references a licensing/quota module
  (import-graph guard). — ci-check

## 4. Priority summary

WF-01 trim M (album-wide shortcut M — owner-emphasized), WF-02 markers M, WF-03 player M
(sequencing order-view 2), WF-04 report M (rich styling 2), WF-05 add tracks M, WF-06 suggestions
M, WF-07 recent M, WF-08 history core M / timeline 2 / quota D.

## 5. Edge-case index (owner-mandated items in this file)

| Case | Behavior |
|---|---|
| Trim A/B | REQ-WF-01, EC-WF-01..04, AC-WF-001..004 |
| Acknowledgement vs trim/target recomputation | EC-WF-04; ack keyed to (track, alert-type), CC-REQ-04 |
| Free-tier counting (DEFERRED) | Rules in AM §6; invariant AC-WF-014; counting rules restated below |
| History readability after quota | AC-WF-014 hard invariant |

Restated free-tier counting rules (DEFERRED — do not build): file name in album folder counts
once; WAV+MP3 pair counts once; references never count; failed runs never count; reports/history
stay readable after free tracks run out.

## 6. Open questions raised here

OQ-15 (trim exactness/latency), OQ-16 (album-wide trim semantics), OQ-17 (marker model),
OQ-18 (history retention), OQ-19 (recent = 10, owner-stated), OQ-21 (report format),
OQ-26 (suggestion rules). Defaults in `00-index.md`.
