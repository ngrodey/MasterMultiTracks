// src/engine/waveform — peak-min/max + RMS waveform bucket builder (MM-T07 /
// arch system-architecture.md §containers "engine.waveform: peak-min/max + RMS
// buckets per pixel grid (2048 buckets/track default)").
//
// Engine purity (WORKER-DIRECTIVES): pure function over interleaved float PCM.
// No UI, no DB, no network, no wall-clock. Deterministic (AC-AM-019).
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mm::engine::waveform
{

inline constexpr std::size_t kDefaultBucketCount = 2048;

struct WaveformSeries
{
    std::size_t bucketCount = 0;
    std::vector<std::int16_t> wavePeak; // interleaved (min, max) pairs; len = 2 * bucketCount
    std::vector<std::int16_t> waveRms;  // RMS magnitude [0..32767]; len = bucketCount
};

// Computes quantized int16 min/max peak pairs and RMS per bucket across
// interleaved float PCM in [-1, 1]. Uses min/max across all channels so stereo
// peaks never phase-cancel. Returns empty series for empty/invalid input.
WaveformSeries buildWaveformBuckets(const float* interleaved,
                                    std::size_t frames,
                                    int channels,
                                    std::size_t targetBuckets = kDefaultBucketCount);

// Slices a stored WaveformSeries proportionally for trimmed region
// [regionStartFrame, regionEndFrame) within totalFrames (zero decode).
WaveformSeries sliceWaveformBuckets(const WaveformSeries& full,
                                    std::int64_t totalFrames,
                                    std::int64_t regionStartFrame,
                                    std::int64_t regionEndFrame);

} // namespace mm::engine::waveform
