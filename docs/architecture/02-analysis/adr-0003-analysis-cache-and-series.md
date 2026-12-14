# ADR-0003: Analysis cache & series storage — per-run BLOB grids in SQLite

**Status:** Accepted (2026-12-02)

## Context
Three requirements jointly decide this: (1) incremental Refresh across hundreds of tracks;
(2) trim handles changing readings **instantly** with A/B, no re-analyze loop;
(3) full history across re-masters. Naive design (store scalars, re-decode on trim) fails (2)
at 4–12 s/track decode cost; sidecar-file caches complicate (3) and DB consistency.

## Decision
Every FULL measurement persists its 100 ms-grid series (**momentary, short-term, K-weighted ms,
5-band frames, spectrum frames uint16, waveform buckets**) as BLOBs in `series` keyed to the
measurement row. Incremental Refresh = `(size, mtime_ns)` fast path with xxh64 escalation on
tie-breaks. Trim/A-B/exclusion/alert work = pure in-memory re-windowing over stored grids
([pseudocode](measurement-pipeline.md)); a trimmed measurement is a *new row referencing the same series*.
Retention: keep BLOBs for last 50 runs per album, scalars forever.

## Alternatives
- **Scalars only + re-decode on trim** — rejected: violates "instantly — no re-export/re-analyze loop".
- **Sidecar `.mms` files per track** — rejected: orphaned-file risk across renames/Drive moves,
  backup split-brain; SQLite single-file aligns with per-computer DB story later (license tier work).
- **Content-hash-first cache (skip size/mtime)** — rejected for first pass: hashing 500 tracks every
  Refresh costs minutes; size+mtime hits >95% of real workflows, hash escalates only on ambiguity.

## Consequences
- DB growth ≈200 KB/track ⇒ ~100 MB at 500 tracks — acceptable; WAL, single writer thread.
- Trimmed **true peak** is bucket-approximated (D-4 in measurement-pipeline), documented limit.
- `engine_ver` column bumps invalidate series semantically (e.g., band edge changes → OQ-1) with a
  background re-measure job, not a schema wipe.
- Series quantization choices (f32 grids, u16 spectrum) fixed at v1; revisit only if rendering
  resolution demands more.
