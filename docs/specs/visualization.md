# Spec: Visualization (`VZ`)

Source intent: `docs/OWNER-FEATURE-LIST.md` § "Visualization".
Priority marks: **M** = MVP, **2** = v2, **D** = DEFERRED.

## 1. Normative definitions

- **Waveform tile**: ~100 ms bucket of the track's waveform rendered as a vertical bar; its
  color is chosen from the tile's short-term loudness vs Target (OQ-14):
  quiet family (blue): ST < target − 2 LU; on-average family (green): target − 2 … + 2 LU;
  hot family (amber): ST > target + 2 LU; plus a red clip accent on tiles where any sample
  window's true-peak estimate ≥ −0.3 dBTP. Palettes remap families to concrete colors.
- **Palette**: a named set of {quiet, average, hot, clip, ui accents} for a **dark** and a
  **light** variant. MVP palettes (owner-stated, 7): Thermal, Fire, Ice, Royal, Mono, Slate,
  Color-blind. The Color-blind palette must pass WCAG AA contrast between adjacent families and
  be distinguishable under deuteranopia/protanopia simulation (checklist item).
- **Custom palette** (owner-stated: Unlimited tier): user-defined colors — **D** with tiering
  (OQ-22); UI hook reserved as a disabled "Custom (Pro)" entry at MVP.
- **Views customization**: per-pane toggles of which stat columns/values render.

## 2. User stories

- **US-VZ-1**: As a DJ/engineer, I can *see* at a glance which parts of each track run hot or
  quiet via tinted DJ-style waveforms.
- **US-VZ-2**: As a reviewer, I sort the tracklist by any stat and open Track Details to read
  stats and suggestions for one track.
- **US-VZ-3**: As a mixing engineer, I keep the visual EQ spectrum always on to compare each
  track's tonal balance against the album's band average (and references).
- **US-VZ-4**: As a user with vision differences, I pick Color-blind or Mono palettes, in dark or
  light mode.
- **US-VZ-5**: As a user on a small laptop, I zoom the whole app down and it stays where I left it.

## 3. Requirements & acceptance criteria

### REQ-VZ-01 Tinted waveforms (M)
- Tracklist rows render the waveform from a precomputed tile series (from ST + peak data — no
  full re-decode at render time).
- Tint recomputes when Target, exclusion A/B, palette, or trim (WF) changes — display-only,
  < 500 ms for the visible rows.
- AC-VZ-001: A fixture track with a designed loud/quiet structure renders tiles of the three
  families in the designed segments (pixel-sampled or data-level assertion in component test). — component
- AC-VZ-002: Changing Target to −16.0 re-tints without re-analysis (tile color re-derivation
  from stored ST data). — component
- AC-VZ-003: Rendering 100 waveform rows in the virtualized tracklist stays ≥ 50 fps scroll on
  the NFR-1 machine. — perf e2e

### REQ-VZ-02 Sortable tracklist + Track Details (M)
- Sort by: name, duration, integrated, TP, LRA, PSR, each band, offset-from-target. Toggle asc/desc.
- Track Details view: full stat set for one track (incl. pair secondary toggle per OQ-04),
  suggestions block (WF-REQ-06), reference comparison block (CC-REQ-02).
- AC-VZ-004: Sorting by integrated LUFS orders rows exactly; sort state persists per album
  session. — component
- AC-VZ-005: Selecting a row opens Track Details with all MVP stats present; hiding a stat via
  Views customization removes it from both panes. — e2e

### REQ-VZ-03 Visual EQ spectrum (M)
- "Always on" panel in the album window (collapsible by user preference, but shown by default).
- Per-track spectrum: magnitude curve across 20 Hz–20 kHz (log x). The underlying spectrum for
  the *album-band comparison* uses the 5-band representation (OQ-08); the fine curve is a
  STFT magnitude average of the track (rendering detail — display only).
- Album comparison: album band-mean curve always overlaid (distinct stroke); per CC-REQ-02,
  active reference overlays render in the same panel per the Spectrum|Loudness|Both mode.
- EC-VZ-01: Trimmed track (WF) shows spectrum recompute for the trimmed region.
- AC-VZ-006: Spectrum panel is visible on album open without user action; switching selected
  track swaps the per-track curve < 300 ms. — e2e
- AC-VZ-007: Band-mean overlay equals stored album band means within plot resolution; toggling a
  reference off removes its curve. — component

### REQ-VZ-04 Palettes (M) + custom (D)
- 7 built-in palettes × dark/light app modes; selection app-wide, persisted.
- EC-VZ-02: Palette change re-tints all rendered waveforms and spectrum strokes immediately.
- EC-VZ-03: "Custom (Pro)" entry is present, disabled, tooltip "Unlimited tier" (tiering D).
- AC-VZ-008: Selecting each of the 7 palettes changes waveform/spectrum colors; dark/light toggle
  switches variants; both persist across restart. — e2e
- AC-VZ-009: Color-blind palette: adjacent family colors have ≥ 3:1 contrast and pass a
  simulated-deuteranopia separation check in a unit test on palette token values. — unit

### REQ-VZ-05 Customizable Views (M)
- A Views menu with checkboxes per stat: which columns show in tracklist, which stat rows show in
  Details. Persisted app-wide (defaults: all on).
- AC-VZ-010: Turning off "LRA" removes the tracklist column and Details row; turns back on
  restores; state persists. — e2e

### REQ-VZ-06 App-wide zoom (M)
- Keyboard: Ctrl+ / Ctrl− / Ctrl0 (Windows; Cmd equivalents on macOS later). Range 50–200 %,
  10 % steps (OQ-20). Zoom applies to the full UI (UI scale, not font-only).
- Persisted app-wide across restarts; Ctrl0 resets to 100 %.
- AC-VZ-011: From 100 %, pressing Ctrl− three times yields 70 % (10 % steps) and the rendered UI
  scale factor matches; app restart restores the zoom. — e2e
- AC-VZ-012: Ctrl0 returns to 100 % at any point. — e2e

## 4. Priority

VZ-01…06 all **M**, except custom palette (D with OQ-22) and macOS Cmd-key bindings (2).
Spectrum *reference overlays* ride CC-REQ-02 sequencing; fine-curve spectrum polish (smoothing,
log/linear toggles) is **2**.

## 5. Non-functional

- NFR: waveforms/spectrum render from stored analysis artifacts only — no decoding in the UI
  process; switching tracks must not re-run measurement.
- NFR: all colors/spacing from palette tokens (see AGENTS.md) so themes are data, not code.

## 6. Open questions raised here

OQ-14 (tint mapping), OQ-20 (zoom range/steps), OQ-22 (custom palette tier — DEFERRED).
Defaults in `00-index.md`.
