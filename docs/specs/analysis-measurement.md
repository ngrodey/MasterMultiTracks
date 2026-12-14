# Spec: Analysis & Measurement (`AM`)

Source intent: `docs/OWNER-FEATURE-LIST.md` § "Analysis & measurement" + § "Reference product facts".
Priority marks: **M** = MVP, **2** = v2, **D** = DEFERRED.

## 1. Normative definitions

- **Lossless format**: WAV, AIFF, FLAC. **Lossy format**: MP3.
- **Track**: one song within an album folder. A WAV+MP3 pair of the same song is **one track**
  with two source files (pairing rule: OQ-03).
- **Integrated LUFS**: EBU R 128 integrated loudness, ITU-R BS.1770-4 K-weighting with absolute
  (−70 LUFS) and relative (−10 LU) gating.
- **True peak (dBTP)**: BS.1770-4 4×-oversampled interpolated peak (all channels, max of |.|).
  Engine rule (OQ-31): max over (a) the vendored libebur128 hann49 interpolants, (b) the
  oracle-pinned interpolator — a bit-exact port of ffmpeg 8.0's true-peak upsampler
  (libswresample 48 k→192 k polyphase: Kaiser b=9, 32 taps, 1024 phases, double precision;
  the corpus generator's own kernel, per the OQ-31 vendor-fallback clause), and (c) the raw
  sample peak of the measured material — the oracle's own 4× grid contains every input sample
  exactly, so its TP can never sit below that floor; the FIR family alone under-reads
  near-Nyquist tones.
- **Measurement extent** (OQ-29): golden gates measure over the oracle extent — the corpus's
  `decoded_sample_count` (ffmpeg-trimmed for MP3; identical to codec-visible extent for lossless).
  Codec padding past that extent is a decoder artifact, not audio material: windowed paths
  (STFT frames, per-window TP warm-up) must never see samples outside it. The facade still
  reports its true codec-visible sample count (decode truth; AC-AM-005 MP3 gap stays QA-owned).
- **LRA**: EBU R 128 loudness range (3 s short-term windows, 100 ms hop, 10 %/95 % smoothed
  percentile, −70 LU absolute gate, −20 LU relative gate, log-normal interpolation per R 128).
- **Short-term series (ST)**: BS.1770-4 short-term loudness, 3 s window, 100 ms hop (OQ-06),
  ungated, stored per track as the time series used for tint, trim recompute and display graphs.
  Grid convention (OQ-27): sample *i* covers `[i·hop, i·hop + 3 s)` measured from audio start —
  identical to the ffmpeg `ebur128` metadata stream (`S` at `pts_time = i·0.1`), which is the
  golden oracle; series length `ceil((duration − 3 s)/0.1 s) + 1` per AC-AM-016.
  Event alignment (T05d): ffmpeg emits its first measurable `S` at event 29 (its momentary
  ring is full 2.9 s after stream start); events 0..28 carry its zero-ring/silence marker,
  so engine index *i* must equal ffmpeg event *i*: indices 0..28 of the engine series are
  the silence floor (`kSilenceFloorLufs`), mirroring the oracle's unmeasurable warm-up
  events.
- **Max S**: maximum of the ST series.
- **PSR (LU)**: true peak (dBTP) − Max S (LUFS) (OQ-07). Higher = more dynamic.
  Max S is the max over the full ST series (AC-AM-016 grid, OQ-27); the corpus stores it per
  fixture as `golden.st_max_lufs` from the same ffmpeg ebur128 oracle stream. Raised by MM-T06:
  `st_anchors[]` sample single time points and do **not** bound Max S on non-stationary fixtures
  (white-burst, gated album tracks deviate by up to ~4.7 LU) — the PSR golden gate uses `st_max_lufs`,
  never anchor maxima.
- **Spectrum artifact (display substrate, VZ-03 / ADR-0003)**: STFT magnitude average over the
  track. Window 8192 samples, periodic Hann (`w[k] = 0.5(1 − cos(2πk/N))`, numpy convention), hop
  `round(rate × 0.1)` samples (100 ms); frames tile from sample 0 plus one right-aligned frame at
  EOF when it doesn't coincide (no region silently dropped). Per frame, mono-summed one-sided
  power across channels; per-bin magnitude is dBFS relative to the coherent full-scale reference
  (`20·log10(√(P[k]/(N/2)))` — a 0 dBFS sine at bin k reads 0 dB), clamped to [−120, 0] and
  quantized to u16
  (`q = round((dB + 120)/120 × 65535)`); the stored artifact is the per-bin **mean over frames on
  the quantized grid** (fixed accumulation order ⇒ byte-identical re-runs, AC-AM-019). The fine
  curve is display-only — measurement truth for tonal balance stays the 5 band levels (OQ-08).
- **Band levels (5)**: flat-weighting RMS per band — Sub 20–60 Hz, Bass 60–250 Hz,
  Low-mid 250–2 000 Hz, High-mid 2 000–6 000 Hz, High 6 000–20 000 Hz — reported in dBFS and as
  dB relative to the track's broadband RMS (OQ-08). Band filters: zero-phase (offline IIR,
  forward-backward) 2nd-order Butterworth cascades, 4th-order effective slope.
- **Album average**: mean integrated LUFS over *included* tracks (see `CC` exclusion rules).
- **Loudness spread**: max − min integrated LUFS over included tracks (OQ-09).
- **Analysis run**: one execution of scan+measure over an album; every run stores a full
  per-track snapshot for history.
- **File change signature**: (mtime, byte size). A file is "changed" when either differs from
  the stored signature (assumption; content-hash is a v2 hardening item).

## 2. User stories

- **US-AM-1**: As a mastering engineer, I drag an album folder (or a discography root) onto the
  app and get complete per-track and per-album measurements in seconds, with no network.
- **US-AM-2**: As an engineer working with both WAV and MP3 masters, I want paired files shown
  as one track so my tracklist isn't doubled.
- **US-AM-3**: As an engineer analyzing mixed-format folders, I want to be warned that MP3s can
  meter louder before I compare them against lossless.
- **US-AM-4**: As an engineer revisiting an album after tweaks, "Refresh Analysis" re-measures
  only what changed and stays fast even with hundreds of tracks.
- **US-AM-5**: As an A&R/producer, I want to see how levels changed between re-masters via full
  run-to-run history.

## 3. Requirements & acceptance criteria

### REQ-AM-01 Batch scan entry points (M)
Drag-and-drop of a folder or files onto the app window; "Analyze Folder" and "Analyze Files"
buttons open native pickers.
- AC-AM-001: Dropping a folder on the window starts a scan of that folder; the album view shows
  its name and track count within 250 ms of drop (scan progress UI even if measurement continues). — e2e
- AC-AM-002: Dropping a single file or multiple files analyzes them as a new album named after
  the containing folder (single files) — e2e
- AC-AM-003: Dropping/analyzing a discography root recursively finds every sub-folder containing
  ≥1 supported audio file; each such folder becomes a separate album, queued for analysis. — e2e
- AC-AM-004: A 200-track folder starts showing per-track results streaming in ≤ 2 s after drop on
  the reference dev machine (see NFR-1). — perf e2e

### REQ-AM-02 Format support (M)
WAV (PCM 16/24/32-float), AIFF, FLAC, MP3 (CBR/VBR, 44.1/48 kHz at MVP; other rates decode but
are flagged informational).
- AC-AM-005: Each supported container decodes to correct sample count and duration for the
  golden fixtures (±0 sample). — golden
- AC-AM-006: An unsupported extension in the folder is ignored (not listed, not counted); a
  supported-extension file that fails to decode is listed in a "failed files" report per album. — e2e
- AC-AM-007: Mono and stereo files measure integrated/TP/LRA per BS.1770-4 channel weighting
  (OQ-23; v1 scope narrowed per arch non-goal #5 / PLAN R-4 — files with more than 2 channels are
  unsupported, see §4). — golden

### REQ-AM-03 WAV+MP3 pairing (M) — edge-case spec
- Pair rule (OQ-03): files in the **same folder** whose stems match case-insensitively after
  stripping the extension are one track.
- Primary member (OQ-04): lossless wins over MP3. All metrics displayed come from the primary;
  the secondary's full measurement set is stored and viewable per track.
- EC-AM-01: Stem matches but durations differ > 2 s → **not** a pair; both files become separate
  tracks and each carries a "possible mismatched pair" informational flag.
- EC-AM-02: Three files same stem (a.wav, a.mp3, a.flac) → one track; primary = a.wav; others
  secondary.
- EC-AM-03: Pair detection runs at scan time; adding a file later via "Add Tracks" re-runs
  pairing for the affected stems only.
- EC-AM-04: A folder with only MP3s has no pairs and no mixing prompt; it analyzes normally.
- AC-AM-008: Fixture folder containing `song.wav` + `song.mp3` yields exactly one track with
  primary `song.wav`; track UI shows a "WAV+MP3" pair badge. — e2e
- AC-AM-009: The pair's secondary MP3 measurement is retrievable from Track Details (LUFS/TP
  diff shown vs primary). — component
- AC-AM-010: Pair files never double-count anywhere in the app (track counts, stats). — unit

### REQ-AM-04 Mixed lossy/lossless folder prompt (M) — edge-case spec
Trigger (OQ-05): album folder contains ≥1 lossy file **without** a lossless pair while also
containing ≥1 lossless file.
- Prompt options: **Analyze all** | **Lossless only** (skip unpaired lossy files, list them under
  "skipped") | **Cancel**.
- The choice persists per album; changing it requires re-running scan from the album menu.
- EC-AM-05: Every lossy file is paired → no prompt (lossy duplicates don't pollute measurements
  because primary is lossless).
- EC-AM-06: Mixed folder where the user chooses "Analyze all" → unpaired MP3s are normal tracks;
  the album header keeps a persistent "mixed formats" info chip.
- AC-AM-011: Fixture mixed folder triggers the prompt before any measurement run; each option
  produces its stated outcome. — e2e
- AC-AM-012: Prompt text states that MP3s can meter louder than lossless. — e2e (copy assertion)

### REQ-AM-05 Per-track measurement (M)
Every analyzed track stores: integrated LUFS, true peak dBTP, LRA, ST series (100 ms hop),
Max S, PSR, 5 band levels, sample rate, duration, channel config.
- AC-AM-013: Integrated within ±0.1 LU of ffmpeg `ebur128` reference on all golden fixtures
  (sine −20 dBFS, pink noise, gated program material, white-burst R128 compliance signals). — golden
- AC-AM-014: LRA within ±0.5 LU of the `ebur128`/pyloudnorm reference on fixtures. — golden
- AC-AM-015: True peak within ±0.1 dB of BS.1770-4 4×-oversampled reference; a 0 dBFS square
  wave fixture reads ≥ +0.1 dBTP (overshoot detection). — golden
- AC-AM-016: ST series length = ceil((duration − 3 s)/0.1 s) + 1; value at a known anchor
  (mid-tone segment) within ±0.1 LU of reference. — golden
- AC-AM-017: PSR = TP − Max S to 0.01 LU precision from the stored components. — unit
- AC-AM-018: A fixture with a 40 Hz sine shows energy concentrated in Sub band (Sub ≥ other bands
  by ≥ 20 dB); a 10 kHz sine concentrates in High. — golden
- AC-AM-019: Analysis is **deterministic**: re-analyzing the identical file byte-for-byte
  reproduces identical stored values (bit-exact). — golden/CI-check

### REQ-AM-06 Album aggregation (M)
Per album: mean loudness (album average), loudness spread, per-band album means, included/excluded
track sets, run-to-run change history.
- AC-AM-020: Album average = arithmetic mean of integrated over included tracks, 0.01 LU
  precision. — unit
- AC-AM-021: Spread = max − min over included tracks. — unit
- AC-AM-022: After each analysis run, the album keeps the prior run's snapshot; a diff view
  (UI is `WF` spec) can report per-track Δintegrated, ΔTP, ΔLRA between any two runs. — unit
- AC-AM-023: Album stats recompute correctly after exclusion changes (see CC spec). — unit

### REQ-AM-07 Incremental Refresh Analysis (M) — edge-case spec
- Change signature = (mtime, size) per file; only changed/new/removed files are re-measured.
- EC-AM-07: File deleted from disk → track marked "missing" (kept in project for history),
  excluded from current stats; a "missing" section lists it.
- EC-AM-08: File replaced with same name but different signature → re-measured; history keeps
  both snapshots.
- EC-AM-09: Pair with one member changed → only the changed member re-measures; primary selection
  unchanged unless the change broke pairing (see EC-AM-01).
- EC-AM-10: Refresh while an analysis is already running for the same album → queued, not
  concurrent; UI shows "refreshing (n/m)".
- AC-AM-024: On a 200-track album where 1 file changed, refresh re-measures exactly 1 file and
  completes < 2 s (cache-hit path). — perf e2e
- AC-AM-025: Unchanged files' stored measurements are byte-identical after refresh (not
  re-rounded, not re-decoded). — unit

### REQ-AM-08 Offline guarantee (M)
- AC-AM-026: With no network interface available, full analyze/refresh/pairing/measurement paths
  complete with no errors. — e2e (CI job with network disabled)
- AC-AM-027: CI-check: engine module contains no HTTP/socket client imports; guard test fails
  the build on violation. — ci-check

### REQ-AM-09 `analyze_track()` orchestration & MeasurementBundle contract (M) — MM-T07

One pure engine call turns a file path + params into a **MeasurementBundle**: every stored
per-track component plus the re-windowable 100 ms grids, in plain data structs. The bundle is
the analysis→store serialization contract: `serializeBundleJson()` emits the canonical JSON
(store's `measurement_bundles.bundle` payload; scalars under fixed keys, series as numeric
arrays) and `bundleSeriesBlobs()` emits the store `series` table's BLOB columns (storage-schema.md
column names verbatim). The store lane implements against these payloads; the engine never opens
the DB (engine purity — WORKER-DIRECTIVES).

- **Modes** (system-architecture.md §C4): `FULL` decodes via the facade (OQ-29 oracle-extent
  clamp when a golden gate declares it) and measures everything. `TRIMMED_FROM_SERIES` performs
  **no decode and no file I/O** (ADR-0003): integrated/LRA/Max S/PSR re-gate over the stored
  short-term grid, bands re-window from the stored band series, TP derives from the stored
  per-tile TP series. A trimmed measurement is a new bundle referencing the same source run
  (`sourceMeasurementId`).
- **Region parameters** are frame indices into the measured extent: `regionStartFrame` inclusive,
  `regionEndFrame` exclusive (end 0 or ≥ extent = to end). The trim UI converts its seconds-from-
  start / seconds-from-end offsets to these frames. A region must leave ≥ 3 s of audio
  (EC-WF-01) — smaller regions are rejected (`invalidRegion`).
- **Re-gate convention (OQ-33, raised by MM-T07):** trimmed loudness re-gates over the stored
  short-term grid with BS.1770-4 sub-block semantics: every 100 ms ST sample is attributed to
  the four 400 ms gating blocks it participates in; absolute gate −70 LUFS, then relative gate
  at (ungated mean − 10 LU) of the region's surviving blocks; integrated = 10·log10(mean gated
  block energy). LRA = EBU Tech 3341 (−70 abs + (ungated mean − 7) rel gates, P95 − P10) over
  the region's ST samples. The grid is ungated ST — re-gating from it is exact for the *grid*,
  and equals a fresh decode pass on the same material up to sub-block boundary effects at the
  cut (bounded by one 400 ms block ≈ 10·log10(4/3) ≈ 1.25 dB worst case, typically ≪ 0.1 LU on
  stationary material). AC-WF-001's ±0.1 LU gate is the binding acceptance test; it holds on
  the corpus fixtures (validated by the region golden test against ffmpeg oracle values of
  hand-cut WAV substrates).
- **Trimmed true peak (OQ-34, raised by MM-T07):** arch decision D-4 approximates trimmed TP
  from waveform buckets (+0.1–0.5 dB error, UI tooltip). The engine instead stores a per-tile
  interpolated TP series (`truePeakSeries`, OQ-30 emission-scoped tiles) and defines trimmed TP
  = max over tiles intersecting the region — **exact for whole-tile regions** (tile boundaries on
  the 100 ms grid; partial boundary tiles use their own emitted interpolants, never warm-up
  material). The engine never reports the bucket approximation. D-4 is superseded by this
  stronger contract; no re-decode is needed for clip-flag exactness.
- Bundle scalars follow REQ-AM-05 (integrated, TP, LRA, Max S, PSR, 5 bands, sample rate,
  duration, channel config) plus status/failure semantics: a failed analysis yields a bundle with
  `status = "failed"` + structured error, never NaN values; silence keeps the −99.9 floor
  (EC-WF-02).

## 4. Edge cases — index of pair/mixed-format behavior (owner-mandated)

| Case | Behavior |
|---|---|
| WAV+MP3 same stem, same folder | One track, lossless primary (REQ-AM-03) |
| Stem match, duration Δ > 2 s | Two tracks + mismatch flags (EC-AM-01) |
| Folder mixes lossy/lossless, ≥1 unpaired lossy | Prompt Analyze all / Lossless only / Cancel (REQ-AM-04); MP3s can meter louder warning |
| All lossy paired | No prompt |
| MP3-only folder | Normal analysis, no prompt |
| Mixed-format album after "Analyze all" | Persistent "mixed formats" info chip on album header |
| FLAC+MP3 pair (non-WAV lossless) | Pair rules apply to any lossless|lossy combination |
| File with >2 channels (5.1, 7.1) | **v1: marked unsupported** — structured decode error, listed in the "failed files" report (AC-AM-006 path); mono…5.1 weighting deferred (OQ-23 amendment, PLAN R-4) |

## 5. Non-functional requirements

- NFR-1: 200-track album (avg 4 min, mixed WAV/MP3, 44.1/16 cold cache) fully analyzed < 90 s
  on the owner's Windows machine; UI responsive (< 100 ms interaction latency) throughout;
  measurement parallelized across cores with a bounded worker pool.
- NFR-2: Measurement engine is a pure library boundary (see AGENTS.md): inputs = file paths +
  params; outputs = plain data; no UI, no DB, no network, no wall-clock inside.
- NFR-3: Memory: streaming decode; peak RSS < 1.5 GB on NFR-1 workload.
- NFR-4: Supported OS: Windows 10/11 x64 (M). macOS 13+ later (2).

## 6. Free-tier counting rules — **DEFERRED** (recorded, not spec'd for build)

Per task directive and OQ-22, monetization is deferred. The rules are recorded here verbatim in
normalized form so the future commercial pass doesn't re-derive them, and so architecture honors
the counters:
- Free tier: 20 tracks per computer; 20-track packs $5; Unlimited $19 (2 computers, custom
  colors); one-time purchase, no subscription.
- Counting: a file name inside an album folder counts once; a WAV+MP3 pair counts once
  (already guaranteed by track identity, AC-AM-010); references never count; failed runs never
  count; reports/history stay readable after free tracks run out (see WF-REQ-08).
- Architecture reservation (M): every completed analysis run writes an immutable accounting row
  (album, track key, outcome) that a future licensing module can sum. No gating UI at MVP.

## 7. Open questions raised here

OQ-01 (stack), OQ-02 (album identity), OQ-03 (pair rule), OQ-04 (pair primary), OQ-05 (mixed
prompt), OQ-06 (ST hop), OQ-07 (PSR), OQ-08 (bands), OQ-09 (spread), OQ-22 (tiering — DEFERRED),
OQ-23 (multichannel — v1 narrowed to mono/stereo, PLAN R-4), OQ-24 (storage), OQ-25 (platform),
OQ-27 (ST grid convention — see ledger), OQ-33 (trim re-gate source grid — pinned in REQ-AM-09),
OQ-34 (trimmed TP from stored tile series — pinned in REQ-AM-09). Defaults in `00-index.md`.
