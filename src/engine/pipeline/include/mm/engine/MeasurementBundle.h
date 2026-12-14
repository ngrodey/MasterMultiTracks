// MM-T07 MeasurementBundle (REQ-AM-09): the engine's single output contract —
// what analysis produces and what the store serializes. Plain data + explicit
// error values only; no UI, no DB, no wall-clock, no locale formatting
// (WORKER-DIRECTIVES "no side channels"). The bundle JSON text itself is built
// by the store lane (schema §C4); this struct IS the contract both sides code
// against: field names in `contract` mirror the JSON keys exactly.
#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "mm/decoder/AudioFile.h"
#include "mm/engine/Loudness.h"
#include "mm/engine/Spectral.h"
#include "mm/engine/Waveform.h"
#include "mm/engine/true_peak.h"

namespace mm::engine::analysis
{

//==============================================================================
// Bundle identity block (schema §C4 measurement_bundles). `contract` pins the
// serialization contract version + engine build so a stored bundle is always
// traceable to the exact code that produced it.
struct BundleIdentity
{
    std::string contract = "measurement-bundle-v1"; // REQ-AM-09 contract id
    std::string engineBuild;                        // engine version string
    double sampleRate = 0.0;                        // measured extent rate (Hz)
    int channels = 0;
};

//==============================================================================
// Loudness block (schema §C4 loudness). Series are the stored re-windowable
// grids on the ffmpeg event grid (OQ-27/OQ-33): index i covers frames
// [i*hop, i*hop + window) with hop = sampleRate/10; ST window 3 s, momentary
// block 400 ms. These are what TRIMMED_FROM_SERIES re-gates from (no decode).
struct BundleLoudness
{
    double integratedLufs = loudness::kSilenceFloorLufs;
    double relativeGateLufs = loudness::kSilenceFloorLufs;
    double lraLu = loudness::kSilenceFloorLufs;
    double maxShortTermLufs = loudness::kSilenceFloorLufs; // == max(ST) (AC-AM-017)

    std::vector<double> stSeries;          // ungated ST, event-aligned (AC-AM-016)
    std::vector<double> momentarySeries;   // BS.1770-4 400 ms blocks [j*hop, j*hop+400ms)
    std::vector<double> unshiftedStSeries; // unshifted 3 s ST [i*hop, i*hop+3s) for trim re-gate
};

//==============================================================================
// True-peak block (schema §C4 true_peak). Tile values are the OQ-30/OQ-31
// max-rule per-tile series in frame order — TRIMMED_FROM_SERIES re-derives
// trimmed TP as max over tiles intersecting the region (OQ-34, supersedes D-4).
struct BundleTruePeak
{
    double fileDbtp = -std::numeric_limits<double>::infinity(); // == max(tiles) (OQ-30)
    double samplePeakDbfs = -std::numeric_limits<double>::infinity();
    std::vector<double> tileSeriesDbtp;            // per-tile dBTP, frame order
};

//==============================================================================
// Spectral block (schema §C4 spectral). bands holds the whole-extent 5-band
// table; bandSeriesDbfs[s] = {b0..b4} per 100 ms hop — the re-windowable
// substrate REQ-AM-09 needs. spectrum holds the quantized STFT display artifact
// (MM-T06 / ADR-0003) when computed.
struct BundleSpectral
{
    spectral::BandLevels bands;                     // whole-extent 5-band table
    std::vector<std::array<double, 5>> bandSeriesDbfs; // per-100ms hop band levels
    double psrDb = 0.0;                             // TP - Max S (AC-AM-017)
    bool hasSpectrum = false;
    spectral::SpectrumArtifact spectrum;
};

//==============================================================================
// The bundle (REQ-AM-09). Exactly one shape for FULL and TRIMMED_FROM_SERIES —
// the same path, region-parameterized. Errors are explicit values: a failed
// analysis returns ok=false + decoder-shaped error_code/message, never an
// exception and never a silent partial bundle.
struct MeasurementBundle
{
    bool ok = false;
    int errorCode = 0;        // AnalysisError value (below) when !ok
    std::string errorMessage;

    BundleIdentity identity;

    // Measured extent in frames (FULL: clamped oracle extent when declared —
    // OQ-29; TRIMMED_FROM_SERIES: the region's frame span). Region frame
    // indices are relative to the measured extent.
    std::int64_t measuredFrames = 0;
    double durationSeconds = 0.0;

    // Echo of the region this bundle describes (frame indices, REQ-AM-09).
    std::int64_t regionStartFrame = 0;
    std::int64_t regionEndFrame = 0; // 0 = to end

    decoder::AudioFileInfo metadata;  // facade AudioFileInfo passthrough (FULL only)
    BundleLoudness loudness;
    BundleTruePeak truePeak;
    BundleSpectral spectral;
    waveform::WaveformSeries waveform;

    std::string sourceMeasurementId;  // TRIMMED_FROM_SERIES provenance
};

enum AnalysisError
{
    analysisOk = 0,
    invalidParams,          // bad region bounds, missing series for a re-gate...
    invalidRegion,          // EC-WF-01: trimmed region leaves < 3 s of audio
    decodeFailed,           // facade DecodeError passthrough (error_code mirrors it)
    measurementFailed,      // engine-internal failure (libebur128 OOM etc.)
};

} // namespace mm::engine::analysis
