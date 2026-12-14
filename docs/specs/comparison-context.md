# Spec: Comparison & Context (`CC`)

Source intent: `docs/OWNER-FEATURE-LIST.md` § "Comparison & context".
Priority marks: **M** = MVP, **2** = v2, **D** = DEFERRED.

Core principle (owner-stated): everything is measured against **the album's own average**, not a
dogmatic −14 LUFS target. The album average is the system's comparison anchor; a custom target
can replace it per album (REQ-CC-03).

## 1. Normative definitions

- **Target**: the album's comparison anchor for an analysis session. Default = album average
  (mean integrated LUFS of included tracks, AM-REQ-06). Custom target replaces it (REQ-CC-03).
- **Included tracks**: album tracks minus the exclusion set when the A/B switch is in state A
  (REQ-CC-05). Excluded tracks are still displayed, measured, and kept in history.
- **Band mean**: per-band level averaged over included tracks (per OQ-08 representation).
- **Alert**: a per-track flag computed against the target — `Loud`, `Quiet`, `Clip` chips, plus
  *colored values* on Gain (loudness offset), Bass, Sub (band drift). Thresholds per OQ-10:
  - Loud: integrated ≥ target + 1.5 LU Quiet: integrated ≤ target − 1.5 LU
  - Clip: true peak ≥ −0.3 dBTP
  - Gain value colored: same condition as Loud/Quiet (shows offset value colored).
  - Bass/Sub value colored: |band Δ vs album band mean| ≥ 3 dB.
- **Acknowledgement**: a per-(track, alert-type) dismissal meaning "the difference is
  intentional" (REQ-CC-04).

## 2. User stories

- **US-CC-1**: As a mastering engineer checking album consistency, I want every track shown
  relative to my album's own average so I don't chase an absolute number.
- **US-CC-2**: As an engineer matching to a reference hit, I want to load one reference song or
  a whole reference album and compare loudness, dynamics, bass and spectrum against it.
- **US-CC-3**: As an engineer targeting a specific level, I want to click the album average and
  type my own LUFS number.
- **US-CC-4**: As a reviewer, I want drifting tracks flagged (Loud / Quiet / Clip), filterable by
  chip, and I want to acknowledge intentional differences so they stop nagging me.
- **US-CC-5**: As a reviewer, I want to exclude an outlier (e.g., an interlude) from the album
  average — and flip exclusions off (A/B) to see the difference instantly.

## 3. Requirements & acceptance criteria

### REQ-CC-01 Album-average-relative display (M)
All comparative UI (waveform tint via VZ, colored values, chips, suggestions) uses the Target.
- AC-CC-001: With no custom target set, Target == album average recomputed live whenever the
  included set changes (exclusion, missing files, add-tracks). — unit
- AC-CC-002: Track Details shows each track's loudness offset ("Gain") in LU relative to Target. — component

### REQ-CC-02 Reference tracks (M)
Load one song or a whole folder (reference album) as reference(s).
- References are a per-album side list. They are **never** included in album average/spread/
  band means, never trigger mixed-folder prompts for the main album, and are marked so the
  future counting rules can exclude them (DEFERRED tier facts).
- Comparison surfaces: loudness (offset vs reference), dynamics (PSR/LRA), bass levels (Bass and
  Sub bands), and the EQ spectrum overlay (rendered in VZ spectrum view).
- Controls: toggle each reference on/off; view mode selector **Spectrum | Loudness | Both**
  controlling what comparisons render.
- Multiple references: supported; each individually toggleable (default assumption; single
  reference would also satisfy the owner text — no contradiction).
- EC-CC-01: A reference file that fails to decode → error toast; not added.
- EC-CC-02: Reference removed from disk → marked missing; existing comparison snapshots keep
  working (stored measurements).
- AC-CC-003: Loading `ref.mp3` adds a reference card showing integrated, LRA, PSR, Bass/Sub band
  levels; main album stats (average/spread) are bit-identical before and after. — e2e + unit
- AC-CC-004: Reference cards show Δ loudness, Δ PSR, Δ Bass, Δ Sub vs main album (or vs Target). — component
- AC-CC-005: The Spectrum | Loudness | Both selector changes which comparison visuals render in
  details/spectrum panes. — component
- AC-CC-006: Toggling a reference off removes it from all comparison visuals without deleting it. — e2e

### REQ-CC-03 Custom LUFS target (M)
Click the displayed album average → inline-edit → type a number.
- Validation (OQ-13): −40.0…0.0 LUFS, one decimal accepted, two displayed; invalid input reverts
  with inline error.
- Once set, Target == custom value everywhere; a "reset to album average" affordance restores.
- AC-CC-007: Setting target −16.0 re-tints waveforms, re-colors values and re-computes chips
  against −16.0 without re-analysis. — e2e
- AC-CC-008: Custom target persists per album across app restarts. — e2e
- AC-CC-009: Input "x" or "+7" or "−55" is rejected with inline message; prior target unchanged. — component

### REQ-CC-04 Alert chips, filtering, acknowledgement (M) — edge-case spec
- Chips: **Loud**, **Quiet**, **Clip** shown on track rows per thresholds (OQ-10, tunable in
  config at MVP).
- Clicking a chip (in header/legend) filters the tracklist to tracks carrying that alert;
  clicking again clears the filter. Multiple chips = OR filter (default; genuine alternative AND
  noted as OQ-10a follow-up, default OR).
- **Acknowledge semantics**: clicking a colored Gain/Bass/Sub **value** acknowledges that alert
  type for that track. Acknowledged alerts: stop flagging (no chip/colored value), are excluded
  from alert counts and report counts, and remain listed (dimmed) in the alerts panel.
- Undo (OQ-11): clicking the dimmed acknowledged value restores flagging.
- Acknowledgement is per-(track, alert-type), persists per album, and survives refresh/re-analysis.
- EC-CC-03: Acknowledging "Loud" on a track that also has "Clip" → Clip still flags.
- EC-CC-04: Threshold change (config edit) does not silently drop existing acknowledgements; they
  re-apply to matching new alerts.
- EC-CC-05: Exclusion A/B or Target change re-computes alerts; an acknowledgement of
  (track, type) suppresses that type regardless of what recomputes it.
- AC-CC-010: Fixture album with designed offsets produces exactly the Loud/Quiet/Clip set
  predicted from thresholds at Target = average. — unit
- AC-CC-011: Clicking "Clip" chip filters to clip tracks only; clicking again restores full list. — e2e
- AC-CC-012: Clicking a colored Gain value removes the Loud/Quiet chip for that track and adds a
  dimmed entry to the alerts panel; clicking the dimmed entry restores the chip. — e2e
- AC-CC-013: Acknowledgements persist across app restart and across a Refresh Analysis. — e2e

### REQ-CC-05 Exclusion + A/B switch (M) — edge-case spec
- Per-track "exclude from average" toggle (track row menu / details). Excluded tracks remain in
  tracklist (visibly marked), keep measurements and history.
- **A/B switch** (owner-stated): a two-state control per album. **A** = exclusions applied
  (default), **B** = exclusions off — every track counts. The exclusion set persists across
  flips. Flipping recomputes average, spread, band means, alerts, tints instantly.
- EC-CC-06: Excluding a track also removes it from band means and from alert recomputation for
  other tracks (its own chips gray out since it isn't in the comparison set).
- EC-CC-07: Excluding all-but-one: average = that track; spread = 0. Excluding all tracks:
  stats show "n/a"; alerts suppressed; UI blocks with message.
- EC-CC-08: "Add Tracks" (WF) to an album with exclusions: new tracks default to included;
  exclusion set unchanged.
- AC-CC-014: Excluding the loudest track changes album average/spread exactly as recomputed from
  the remaining set. — unit
- AC-CC-015: A/B flip between A and B toggles which set feeds every stat/alert/tint; exclusion
  marks stay visible in both states. — e2e
- AC-CC-016: Exclusion state and A/B state persist per album across restart. — e2e

## 4. Priority

All requirements M (MVP). Reference-album *spectrum overlay rendering* depends on VZ spectrum
view; if sequencing forces, "Loudness|Both" MVP may hide Spectrum until VZ-REQ-03 lands — the
selector itself is still M.

## 5. Edge-case index (owner-mandated items in this file)

| Case | Behavior |
|---|---|
| Exclusion A/B | REQ-CC-05, EC-CC-06..08, AC-CC-014..016 |
| Acknowledgement semantics | REQ-CC-04, EC-CC-03..05, AC-CC-010..013 |
| References vs counting rules | References never count toward tier totals (D, recorded in AM §6); never in album stats (AC-CC-003) |
| Mixed-folder prompt interaction | References never trigger AM-REQ-04 prompt |

## 6. Open questions raised here

OQ-10 (+10a) alert thresholds & multi-chip filter logic, OQ-11 acknowledge undo, OQ-12 A/B
semantics, OQ-13 target validation. Defaults in `00-index.md`. None blocks MVP.
