# L2 — System Architecture

Framework-agnostic module design with JUCE-specific bindings noted. C4: Context → Containers → Components.

## C4 Level 1 — Context

```
 ┌──────────────┐  drag-drop / folder pick   ┌─────────────────────────────┐
 │ Owner (DJ /  │ ─────────────────────────► │   MasterMultitracks app     │
 │ mastering    │  listen-back, spots, trims │   (Windows 10/11 x64,       │
 │ user)        │ ◄───────────────────────── │    100% offline)            │
 └──────────────┘  waveforms, spectrum,      └──────┬──────────────┬───────┘
                alerts, reports                     │              │
                              read PCM files  %APPDATA%\MasterMultitracks\
                              (WAV AIFF FLAC  (mm.db: runs, stats, series,
                               MP3 pairs)     spots, acks, settings)
```

External systems: the **filesystem** (album folders, discographies — read-only except nothing;
app never writes user audio) and the **OS audio device** (playback). No network in v1.

## C4 Level 2 — Containers (one process; threads noted)

```
UI main thread                     Analysis pool (N=cores-1 workers)      Player thread (audio CB)
┌───────────────────────┐          ┌──────────────────────────────┐       ┌─────────────────┐
│ ui.shell: views,      │  jobs    │ engine.pipeline:             │       │ player:         │
│  tracklist/spectrum/  │ ───────► │  decoder → loudness-meter →  │       │ AudioDeviceMgr  │
│  details/spots/trim/  │ ◄─────── │  spectral-analyzer →         │       │ AudioProcessor- │
│  report/exporter      │ results  │  series-builder              │       │ Player + source │
└──────────┬────────────┘          └──────────────┬───────────────┘       │ seek/trim       └──┘
           │                                      │                       └─────────────────┘
           ▼                                      ▼
┌─────────────────────────────┐    ┌──────────────────────────────┐
│ app.core (shared, main):    │    │ store: SQLite (WAL)          │
│  album-model: aggregates,   │    │  + analysis-cache (size+     │
│  alert-engine, trim-model,  │◄──►│    mtime keyed) + series     │
│  settings, palette/zoom     │    │  BLOBs                       │
└─────────────────────────────┘    └──────────────────────────────┘
```

Container boundaries are **JUCE-module-shaped** (each maps to one CMake target / translation-unit
cluster so parallel workers don't collide — this is the lane partition MM-PLAN will want):

| Container | Contents | Depends on |
|---|---|---|
| `decoder` | `AudioFormatManager` (wav/aiff/flac/mp3), `ResamplingAudioFormat` bypass (measure at native rate), file identity hashing | JUCE audio formats |
| `engine.loudness` | libebur128 wrapper: push blocks → momentary/short-term 100 ms grid, integrated (gated), LRA, sample+true peak; **re-gating library**: recompute integrated/LRA/PSR from stored grids for trimmed ranges | libebur128 |
| `engine.spectral` | STFT (8192 Hann, hop=100 ms), 5-band power sums per hop, log-spaced spectrum frames (uint16 quantized); band boundaries from settings (defaults in [measurement-pipeline](measurement-pipeline.md)) | juce::dsp::FFT |
| `engine.waveform` | peak-min/max + RMS buckets per pixel grid (2048 buckets/track default) | — |
| `store` | schema + DAO + migrations; series BLOB codecs; cache-key logic `(path, size, mtime_ns)` → content-hash escalation only on tie-break | SQLite amalgamation |
| `album-model` | album aggregate math (mean/spread with exclusions + custom target), trim-state machine, A/B state, pair-detection (WAV+MP3 stem match) + lossy/lossless prompt policy | store |
| `alert-engine` | pure function: (track stats, album aggregate, acks, thresholds) → chips {Loud, Quiet, Clip} per column; never stored, always derived | album-model |
| `player` | device mgmt, transport, seek-to-trim-in, playhead observable for spot marking | JUCE audio devices |
| `ui.*` | views (tracklist, details, spectrum, spots, settings), palette/zoom system — **consumes derived models only; no engine calls from paint paths** | album-model |
| `report` | self-contained interactive HTML (embedded JSON+JS, no CDN) + plain-text copy-paste renderer | album-model |

## C4 Level 3 — key component note: engine.pipeline

```
run_analysis(track, variant, trim_range?, mode=FULL|TRIMMED_FROM_SERIES):
  if mode == TRIMMED_FROM_SERIES:            # ADR-0003 — no decode
      re_gate(series.momentary, trim)        → integrated, LRA, PSR
      band_series_rewindow(series, trim)     → 5-band values
      peak_from(waveform_buckets, trim)      → sample+true-peak approx (see caveat)
  else:                                      # FULL — decode path
      pcm = decode(path)                     # native rate, float32 interleaved
      libebur128.push(pcm) in 512-frame blocks → grids + TP
      stft_sums(pcm)   → band grid + spectrum frames
      buckets(pcm)     → waveform series
      persist(series, stats, run_id)
```

## Data flow — "Refresh Analysis" (the spine interaction)

1. **Scan**: enumerate album folder → per-file `(size, mtime_ns)`. Diff against `tracks` rows.
2. **Classify**: unchanged → reuse latest measurement (`INSERT ... SELECT` copy-forward into new run);
   changed/new → job. Deleted → row tombstone (history preserved).
3. **Pair pass**: stem-equal WAV+MP3 → one `tracks` row + two `variants`; if mixed lossy/lossless
   inside one album → one prompt with policy (measure lossless as canonical; MP3 variant kept visible).
4. **Dispatch** jobs to pool (bounded queue, cooperative cancel; progress % = completed/total).
5. **Barrier**: on pool drain → recompute album aggregate (excluding excluded tracks; honoring
   per-track trim state) → alert diff → UI chips update; `runs` row closes with counts
   {measured, reused, failed}.
6. **Invariant**: a run is append-only; history view = measurements ordered by `run.started_at`.
   Failed measurements never invalidate the previous good row (Hot Spotter parity: failed runs don't count).

## Threading & correctness model

- Analysis pool workers never touch UI or DB; they return POD result structs over a queue; a single
  DB writer thread serialises writes (WAL mode, `synchronous=NORMAL`).
- Player audio callback is lock-free: it reads a pre-decoded ring from the track's *measurement
  buffer only when playing* — playback decodes through JUCE `AudioTransportSource`, independent of
  engine decode (no shared state).
- UI reads immutable snapshots of `album-model` (generation counter; no partial aggregate mid-refresh).

## Failure modes (traced before components, per first principles)

| Failure | Behavior |
|---|---|
| Corrupt/unreadable file | decode throws → `measurements.status=failed` + reason string; previous stats kept visible; failed never counted; chip "⚠ unreadable" in details only |
| File changed *during* analysis | post-read re-stat ≠ pre-stat → job discarded, re-enqueued once, then flagged |
| DB locked / disk full | writer thread retries with backoff; scans continue read-only; UI banner degrades to "history not saved" |
| Huge >2ch file | v1: mark unsupported (OQ-6), measure stereo downmix only if user opts in settings — default skip |
| Extreme album (2k tracks) | scan diff is metadata-only (<1 s); series lazy-loaded per visible track; DB WAL checkpoint on idle |
| Crash mid-run | run row left `open`; on startup, open run → treated as aborted, previous run remains authoritative |

## SOURCES
- Requirement behaviors driving flows: [`../03-dossiers/requirements-traceability.md`](../03-dossiers/requirements-traceability.md).
- Grid/series design rationale: [ADR-0003](adr-0003-analysis-cache-and-series.md).
- Measurement semantics behind `re_gate`: [measurement-pipeline.md](measurement-pipeline.md).
- Decode capability: docs.juce.com juce_audio_formats (see [stack-evaluation](stack-evaluation.md) SOURCES).
