// Schema v1 DDL — verbatim from docs/architecture/02-analysis/storage-schema.md
// (MM-T08 card: "storage-schema.md DDL verbatim"). Do not reflow or "fix" the
// table statements; the doc is the contract.
#include "mm/store/Schema.h"

namespace mm::store
{
    const char* ddlV1Up()
    {
        return R"SQL(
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

-- ==== MM-T08 addendum (AM §6 architecture reservation; card scope "accounting
-- rows"). storage-schema.md lacks this table — flagged to the orchestrator to
-- amend the doc. AM §6: "every completed analysis run writes an immutable
-- accounting row (album, track key, outcome) that a future licensing module
-- can sum. No gating UI at MVP."
CREATE TABLE accounting_rows(
  id INTEGER PRIMARY KEY,
  run_id INTEGER NOT NULL REFERENCES runs(id),
  album_id INTEGER NOT NULL REFERENCES albums(id),
  track_key TEXT NOT NULL,              -- variant path (file identity; pairs count once via track)
  outcome TEXT NOT NULL CHECK(outcome IN('measured','reused','failed')),
  recorded_at INTEGER NOT NULL
);
CREATE INDEX ix_acct_run ON accounting_rows(run_id);

-- Enforce the append-only invariants the schema comments declare
-- (measurements history + immutable accounting). DELETE stays legal for
-- CASCADE and series-retention paths.
CREATE TRIGGER meas_append_only BEFORE UPDATE ON measurements
BEGIN SELECT RAISE(ABORT, 'measurements is append-only (insert new rows instead)'); END;
CREATE TRIGGER accounting_append_only BEFORE UPDATE ON accounting_rows
BEGIN SELECT RAISE(ABORT, 'accounting_rows is immutable (AM §6)'); END;
)SQL";
    }

    const char* ddlV1Down()
    {
        // Reverse dependency order; every v1 object removed.
        return R"SQL(
DROP TABLE IF EXISTS series;
DROP TABLE IF EXISTS measurements;
DROP TABLE IF EXISTS suggestions;
DROP TABLE IF EXISTS reference_links;
DROP TABLE IF EXISTS spots;
DROP TABLE IF EXISTS acknowledgements;
DROP TABLE IF EXISTS accounting_rows;
DROP TABLE IF EXISTS runs;
DROP TABLE IF EXISTS variants;
DROP TABLE IF EXISTS tracks;
DROP TABLE IF EXISTS settings;
DROP TABLE IF EXISTS albums;
)SQL";
    }
} // namespace mm::store
