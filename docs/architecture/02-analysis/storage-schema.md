# L2 — Storage Schema (SQLite, single DB)

Location: `%APPDATA%\MasterMultitracks\mm.db` (WAL, foreign keys ON, `user_version` pragma migrations).
Rationale for BLOB-in-DB vs sidecar files: [ADR-0003](adr-0003-analysis-cache-and-series.md).

```sql
PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON; -- schema via PRAGMA user_version (int)

CREATE TABLE albums(
  id INTEGER PRIMARY KEY,
  name TEXT NOT NULL,
  folder_path TEXT NOT NULL,          -- canonical Win path, case-folded compare
  added_at INTEGER NOT NULL,          -- epoch ms
  custom_target_lufs REAL,            -- NULL = use album average
  ab_exclude_off INTEGER NOT NULL DEFAULT 0,   -- A/B switch for exclusions
  settings_json TEXT NOT NULL DEFAULT '{}'     -- per-album overrides (thresholds, trim shortcuts)
);

CREATE TABLE tracks(
  id INTEGER PRIMARY KEY,
  album_id INTEGER NOT NULL REFERENCES albums(id) ON DELETE CASCADE,
  stem TEXT NOT NULL,                 -- case-folded filename w/o ext — pairing key
  display_name TEXT NOT NULL,
  added_at INTEGER NOT NULL,
  excluded INTEGER NOT NULL DEFAULT 0,          -- excluded from album average
  trim_in_ms INTEGER, trim_out_ms INTEGER       -- NULL = untrimmed (album-wide shortcuts write these)
);

CREATE TABLE variants(                  -- one row per physical file; WAV+MP3 pair = 2 rows
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,
  path TEXT NOT NULL UNIQUE,
  format TEXT NOT NULL CHECK(format IN('wav','aiff','flac','mp3')),
  codec_class TEXT NOT NULL CHECK(codec_class IN('lossless','lossy')),
  size INTEGER NOT NULL, mtime_ns INTEGER NOT NULL,
  content_hash TEXT,                    -- xxh64; filled on tie-break or manual refresh
  duration_ms INTEGER, sample_rate INTEGER, channels INTEGER,
  UNIQUE(track_id, path)
);

CREATE TABLE runs(
  id INTEGER PRIMARY KEY,
  album_id INTEGER NOT NULL REFERENCES albums(id) ON DELETE CASCADE,
  started_at INTEGER NOT NULL, finished_at INTEGER,
  trigger TEXT NOT NULL CHECK(trigger IN('initial','refresh','trim','add_tracks','reference')),
  status TEXT NOT NULL DEFAULT 'open' CHECK(status IN('open','done','aborted')),
  measured INTEGER DEFAULT 0, reused INTEGER DEFAULT 0, failed INTEGER DEFAULT 0
);

CREATE TABLE measurements(              -- append-only; history = rows across runs
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,
  variant_id INTEGER NOT NULL REFERENCES variants(id),
  run_id INTEGER NOT NULL REFERENCES runs(id),
  trim_in_ms INTEGER, trim_out_ms INTEGER,   -- what range this row measured (NULL=NULL)
  integrated_lufs REAL NOT NULL,
  lra_lu REAL,
  true_peak_dbtp REAL NOT NULL,
  sample_peak_dbfs REAL,
  psr_db REAL,                          -- max(short-term) - integrated   (OQ-2)
  st_max_lufs REAL,
  band_sub_db REAL, band_bass_db REAL, band_lowmid_db REAL,
  band_highmid_db REAL, band_high_db REAL,    -- log-mean definitions: measurement-pipeline.md
  status TEXT NOT NULL DEFAULT 'ok' CHECK(status IN('ok','failed')),
  fail_reason TEXT,
  engine_ver INTEGER NOT NULL           -- libebur128/schema semantics version; invalidate on bump
);
CREATE INDEX ix_meas_track_run ON measurements(track_id, run_id);

CREATE TABLE series(                    -- the re-windowable grids (ADR-0003); one per FULL measurement
  measurement_id INTEGER PRIMARY KEY REFERENCES measurements(id) ON DELETE CASCADE,
  grid_ms INTEGER NOT NULL,             -- 100 nominal
  momentary_db BLOB NOT NULL,           -- f32[n]
  shortterm_db BLOB NOT NULL,           -- f32[n]
  ms_linear    BLOB NOT NULL,           -- f32[n] K-weighted mean-square per grid step (enables exact re-integration)
  wave_peak    BLOB,                    -- i16 x2 (min,max) dBFS-quantized, 2048 buckets
  wave_rms     BLOB,                    -- i16 dBFS buckets
  band_frames  BLOB,                   -- 5 x f32[n] (log dB per grid step)
  spectrum_frames BLOB,               -- uint16 [cols x 256 rows], cols=duration/grid, log-frequency
  sample_rate INTEGER NOT NULL
);

CREATE TABLE spots(
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,
  t_ms INTEGER NOT NULL,
  freq_hz REAL,                         -- NULL = time-only spot (S key); set for spectrum+S
  note TEXT NOT NULL DEFAULT '',
  color_tag TEXT,
  created_at INTEGER NOT NULL
);

CREATE TABLE acknowledgements(          -- "click a colored value to stop it being flagged"
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,
  alert_kind TEXT NOT NULL CHECK(alert_kind IN('loud','quiet','clip')),
  column TEXT NOT NULL CHECK(column IN('gain','bass','sub','lowmid','highmid','high','lra','psr')),
  created_at INTEGER NOT NULL,
  UNIQUE(track_id, alert_kind, column)
);

CREATE TABLE suggestions(               -- mix suggestions: dismissable, restorable
  id INTEGER PRIMARY KEY,
  track_id INTEGER NOT NULL REFERENCES tracks(id) ON DELETE CASCADE,
  run_id INTEGER NOT NULL REFERENCES runs(id),
  kind TEXT NOT NULL, body TEXT NOT NULL,
  dismissed INTEGER NOT NULL DEFAULT 0
);

CREATE TABLE settings(key TEXT PRIMARY KEY, value TEXT NOT NULL);
-- keys used: palettes(theme, palette_id), zoom, thresholds(loud/quiet/clip), band_edges_hz[],
-- view_columns_tracklist, view_columns_details, recent_albums(last 10), reference_album_ids

CREATE TABLE reference_links(           -- reference tracks/albums loaded for comparison
  id INTEGER PRIMARY KEY,
  host_album_id INTEGER NOT NULL REFERENCES albums(id) ON DELETE CASCADE,
  ref_track_id INTEGER REFERENCES tracks(id) ON DELETE CASCADE,
  ref_album_id INTEGER REFERENCES albums(id) ON DELETE CASCADE,
  visible INTEGER NOT NULL DEFAULT 1,
  mode TEXT NOT NULL DEFAULT 'both' CHECK(mode IN('spectrum','loudness','both'))
);
```

**Cache semantics.** Incremental Refresh key = `(path, size, mtime_ns)` equality against latest `ok`
measurement; on equal-size/same-stem ambiguity (copy-ins with preserved mtime) escalate to
`xxh64` content hash (streaming, <1 s/track). Content hash is *not* mandatory on first scan — the
size+mtime fast path is what keeps "hundreds of tracks" smooth.

**History semantics.** "Full change history between analysis runs" = `measurements` joined to
`runs` for a track, ordered; report/history stays readable even if a later run failed (failed rows
never replace `ok` rows in current-view queries; views read `MAX(run.started_at) WHERE status='ok'`).

**Retention.** Per album: keep last `N=50` FULL series BLOB sets (older measurements keep scalar
stats, drop BLOBs) — keeps DB ≲150 KB/track × recent window; history numbers remain fully readable.

## SOURCES
- Feature requirements behind each table: pair/lossy prompt (variants), history (runs+measurements),
  trim instant A/B (measurements.trim_* + series), acks/exclusion/A-B (acknowledgements, tracks.excluded,
  albums.ab_exclude_off), spots (spots), suggestions lifecycle (suggestions), custom target
  (albums.custom_target_lufs): all in `docs/OWNER-FEATURE-LIST.md`, mapped in
  [`../03-dossiers/requirements-traceability.md`](../03-dossiers/requirements-traceability.md).
- BLOB sizing budgets: [measurement-pipeline.md#performance-budget](measurement-pipeline.md#performance-budget).
