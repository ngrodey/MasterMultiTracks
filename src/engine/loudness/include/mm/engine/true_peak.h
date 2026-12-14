// src/engine/loudness — MM-T05 true peak (MM-PLAN §5 card MM-T05; spec AM
// REQ-AM-05 / AC-AM-015; ADR-0002 "vendored libebur128, ffmpeg as CLI oracle
// only"; arch measurement-pipeline.md §1 row "True peak", §2 trim note).
//
// Pure library boundary (WORKER-DIRECTIVES "Engine purity"): inputs = plain
// data + params, outputs = plain data structs. No UI/DB/network — the CI
// purity guard (.github/scripts/purity_guard.py) enforces this over src/engine.
// Deterministic: same samples -> bit-identical results (no clock, no RNG).
#pragma once

#include <cstddef>
#include <vector>

namespace mm::engine::loudness
{

//==============================================================================
// True peak (dBTP): ITU-R BS.1770-4 4x-oversampled interpolated peak, max of
// |.| over all channels (spec AM §1 "True peak (dBTP)"). Implementation truth
// per ADR-0002: the vendored libebur128 polyphase FIR interpolator (4x for
// sample rates < 96 kHz) — the same algorithm family the ffmpeg ebur128 oracle
// reports; golden tolerance true_peak_dbtp = ±0.1 dB
// (fixtures/expected/tolerances.json "engine_vs_golden").
//
// `interleaved` is f32 PCM in libebur128's scale (full-scale = 1.0), exactly
// what mm::decoder::PcmWindow carries — the TP path never rescales samples
// (AC-AM-015: a 0 dBFS square fixture must read >= +0.1 dBTP overshoot).
//
// Returns -inf for silent input; NaN inputs are treated as 0 magnitude
// (measurement never propagates NaN into stored metrics).
double truePeakDbtp(const float* interleaved, std::size_t frames,
                    int channels, double sampleRate);

inline double truePeakDbtp(const std::vector<float>& interleaved,
                           std::size_t frames, int channels, double sampleRate)
{
    return truePeakDbtp(interleaved.data(), frames, channels, sampleRate);
}

//==============================================================================
// Per-window true-peak series for the VZ-01 red clip accents (spec VZ §1:
// "red clip accent on tiles where any sample window's true-peak estimate >=
// -0.3 dBTP"). One max-of-|.| 4x-oversampled TP per tile window, computed with
// an `overlapFrames` FIR warm-up carried from the previous window so boundary
// interpolants are never starved of taps (independent raw windows under-read
// transients at their edges).
//
// Returns tiles = ceil(frames / windowFrames) values in dBTP; empty on invalid
// params. Tile attribution (OQ-30/OQ-31): a tile's value is the max of the
// interpolants emitted while feeding the tile's OWN frames (warm-up is filter
// context only) and the raw sample peak of those same frames — never warm-up
// material. Deterministic and streaming-friendly: a caller feeding successive
// file regions gets the same numbers as one call over the concatenation when
// the region boundary coincides with a tile boundary (the engine's 100 ms grid
// case), because each tile only depends on its own window + warm-up tail.
std::vector<double> truePeakWindows(const float* interleaved, std::size_t frames,
                                    int channels, double sampleRate,
                                    std::size_t windowFrames,
                                    std::size_t overlapFrames = 48);

} // namespace mm::engine::loudness
