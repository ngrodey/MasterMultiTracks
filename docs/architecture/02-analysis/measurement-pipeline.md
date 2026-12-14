# L2 — Measurement Pipeline (5-band + short-term loudness approach, file-level pseudocode)

## 1. Standards anchoring

| Metric | Definition used | Source of implementation |
|---|---|---|
| Integrated LUFS | BS.1770-4 K-weighting (16.81 Hz HPF + 1681 Hz +4 dB shelf, bilinear-resampled per rate), two-stage gating (abs −70 LUFS, then rel −10 LU) over 400 ms/100 ms-step sub-blocks | libebur128 |
| Momentary / short-term | 400 ms / 3 s sliding windows, updated every 100 ms | libebur128 grid; stored every `grid_ms=100` |
| LRA | EBU Tech 3341: ST distribution, −70 LUFS abs gate, relative gate at (ungated mean − 7 LU), then P95 − P10, reported in LU | libebur128 |
| True peak | BS.1770-3 Annex 2: 4× polyphase FIR oversampling of K-weighted? — **of the input signal** per spec, dBTP | libebur128 (conformance-tested) |
| PSR | `max(short-term) − integrated` (mastering-community PLR/PSR) — **OQ-2** confirm vs momentary-max variant | derived from stored ST grid |
| 5-band tonal | band-mean-power → dBFS; bands default **sub 20–60, bass 60–250, low-mid 250–2k, high-mid 2k–6k, high 6k–20k Hz** — edges are settings keys (**OQ-1: owner to confirm**) | own STFT stage |
| Tint/context | every stat compared to **album column mean** (arithmetic mean of per-track LUFS / band dB over included tracks — **OQ-4**) | album-model |

## 2. Why store *series*, not just scalars (the trim trick)

The feature "drag trim handles → readings update instantly, no re-analyze loop" (requirement §Workflow)
is only smooth if per-file measurement is decomposed into re-windowable grids:

- `momentary_db[t]`, `ms_linear[t]` (K-weighted mean-square per 100 ms): R128 integrated over any
  trimmed range = re-apply abs/rel gating to in-range momentary frames, then `10·log10(mean ms) − 0.691`.
  **Exact** (same sub-block math, range-limited).
- `shortterm_db[t]`: LRA (percentiles+gates) and PSR recompute in O(n) over range.
- `band_frames[b][t]`: trimmed band means = mean of in-range frame powers.
- `wave_peak[i]`: 2048 buckets, tint coloring + trimmed sample-peak approx.
- **True peak under trim** = `bucketPeak(trim) + (TP − samplePeak)` measured globally — approximation
  (error ≈ 0.1–0.5 dB; document in UI tooltip). Exactness requires samples; re-decode on demand if
  user drags trim within ±1 s of the clip-flag threshold. Decision D-4.

## 3. Pipeline pseudocode (one file, engine.thread)

```
fn measure_full(file, cfg) -> (stats, series):
  reader = audio_formats.createReaderFor(file)         # wav|aiff|flac|mp3, native rate, f32
  assert reader.channels in (1,2)                      # OQ-6 guard
  eb = ebur128_init(rate, channels, MODE_S|MODE_I|MODE_L|MODE_TRUE_PEAK)
  st = stft_new(size=8192, win=hann, hop=round(rate*0.1))   # 100 ms hop
  buckets = bucket_tracker(n=2048)
  grid = grids_new()
  while (blk = reader.read_block(512)):                # streaming, ~4 MB RSS per worker
      eb.push(blk)                                     # momentary/ST/integrated/TP accumulate
      buckets.push(blk)
      if st.accepting():                               # every hop:
          f = st.next_frame(blk)                       # 8192-pt FFT per channel
          p_bin = |f_ch0|² + |f_ch1|²                  # mono-summed power spectrum
          grid.momentary += eb.momentary_at(t)         # f32
          grid.shortterm  += eb.shortterm_at(t)
          grid.ms        += k_weighted_ms(blk_window)  # accumulated per 100 ms exactly
          for b in 0..4: grid.band[b] += 10log10(sum(p_bin[edges[b]]) / bin_bw_norm)
          grid.spectrum += quantize_u16(log_resample(p_bin, 256))  # 20 Hz..20 kHz, 256 rows
  integrated = eb.integrated_gated()                   # abs -70 then rel -10
  lra        = eb.lra_tech3341()
  tp         = eb.true_peak_dbtp()
  psr        = max(grid.shortterm) - integrated        # OQ-2
  bands[b]   = 10log10(mean_linear(grid.band_logpower[b]))   # energy-mean over time
  return stats(integrated, lra, tp, psr, bands...), series(grid, buckets)
```

```
fn remeasure_trimmed(series, trim_ms, cfg) -> stats:      # NO decode, NO file I/O
  lo, hi = grid_index(trim_ms)
  m = grid.momentary[lo:hi]; ms = grid.ms[lo:hi]
  integrated = r128_regate(m, ms)                         # abs/rel gate within range
  lra        = tech3341(grid.shortterm[lo:hi])
  psr        = max(grid.shortterm[lo:hi]) - integrated
  bands[b]   = energy_mean(grid.band[b][lo:hi])
  tp         = approx_tp(buckets[trim], series.tp_offset)  # D-4 approximation
  return stats(...)
```

## 4. Album aggregation + alert rules (pure functions, main thread)

```
fn album_stats(album, run, ab_exclude_off):
  incl = tracks where not (excluded AND not ab_exclude_off)
  mean = arithmetic_mean(incl.integrated)                # OQ-4
  spread = max - min
  target = album.custom_target_lufs ?? mean              # "click album average, type a number"
  col_means[b] = arithmetic_mean(incl.bands[b])          # per-band reference for tint

fn alerts(track, album, acks, th):
  d = track.integrated - (album.target)
  chips = []
  if d >  +th.loud_lu  and not ack(loud)  : chips += Loud
  if d <  -th.quiet_lu and not ack(quiet) : chips += Quiet
  if track.true_peak_dbtp >= th.clip_dbtp and not ack(clip): chips += Clip
  for b in bands: |track.band[b] - album.col_means[b]| > th.band_lu  and not ack(b)
                  -> tint column b hot (Gain/Bass/Sub click-to-ack)
  # defaults (OQ-3, all settings): th.loud=th.quiet=1.5 LU, th.clip=-0.3 dBTP, th.band=3.0 LU
```

## 5. Waveform tint coloring (UI, but the data contract lives here)

`wave_peak` buckets + per-bucket RMS → color ramp keyed to deviation from album mean/target:
blue (≤ −3 LU), green (≈ album average ±1), amber (≥ +2 LU); thresholds share the alert table.
Palette system = 7 ramps × dark/light over these 3 anchors + spectrum colormap reuse.

## Performance budget <a name="performance-budget"></a>

Unit: 3-min 48 kHz stereo track (8.64 M frames), MSVC x64 AVX2, per worker:

| Stage | Cost |
|---|---|
| Decode WAV/AIFF (stream) | < 1 s |
| Decode FLAC (JUCE flaclib) | ~2–3 s |
| Decode MP3 (JUCE MP3AudioFormat) | ~5–9 s ← batch bottleneck |
| libebur128 push+gates+TP | ~1–2 s |
| STFT 8192/hop 4800, 2ch (~3600 FFTs) | ~0.1–0.2 s |
| Band sums + spectrum quantize | ~0.1 s |
| Waveform buckets | ~0.1 s |
| **Total per worker** | **~4–12 s/track (lossy-heavy)** |

Pool = cores−1 (8-core machine ⇒ 7 workers): **100-track album ≈ 1–3 min cold; 300–500 tracks ≈ 5–12 min cold.**
Warm Refresh: metadata scan O(files) < 1 s + zero decodes when nothing changed ⇒ "stays smooth with
hundreds of tracks" requirement met with headroom. Trim/exclusion/A-B/alert re-derivation: pure
in-memory passes over ≤2 MB of stored series ⇒ sub-100 ms per track, album-wide <1 s.

Storage per 3-min track: grids ≈ 22 KB + bands 36 KB + waveform ≈ 16 KB + spectrum (256 cols × 256 rows
uint16) 128 KB ⇒ **≈ 200 KB/track ⇒ 500-track album ≈ 100 MB DB** (WAL-friendly; retention trims old BLOBs, scalars stay forever).

## SOURCES
- libebur128 API + true-peak FIR/conformance: github.com/jiixyj/libebur128 (see [stack-evaluation](stack-evaluation.md) SOURCES).
- EBU R 128 / Tech 3341 / BS.1770-4 semantics as tabled (owner requirement cites "EBU R 128 / integrated LUFS industry-standard engine").
- M0 acceptance binds these to the ffmpeg oracle: [`../01-summary/milestones-and-nongoals.md`](../01-summary/milestones-and-nongoals.md); raw ffmpeg availability: [`../03-dossiers/toolchain-probe.md`](../03-dossiers/toolchain-probe.md).
