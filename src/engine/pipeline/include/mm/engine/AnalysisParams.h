// src/engine/pipeline — MM-T07 analyze_track() orchestration params (spec AM
// REQ-AM-09; PLAN §5 card MM-T07). Plain-data params struct: the engine takes
// file paths + params and returns plain data (NFR-2 / WORKER-DIRECTIVES "no
// side channels"). No UI, no DB, no network, no wall-clock inside.
#pragma once

#include <cstdint>

#include "mm/engine/Spectral.h"

namespace mm::engine::analysis
{

//==============================================================================
// MeasurementBundle mode (system-architecture.md §C4; REQ-AM-09):
//   FULL               — decode via the facade and measure everything, storing
//                        the re-windowable 100 ms grids.
//   TRIMMED_FROM_SERIES— NO decode and NO file I/O (ADR-0003): scalars re-gate
//                        / re-window from the stored series of a FULL bundle.
enum class BundleMode : int
{
    full = 0,
    trimmedFromSeries = 1,
};

//==============================================================================
// Parameters for one analyze_track() call (REQ-AM-09).
struct AnalysisParams
{
    BundleMode mode = BundleMode::full;

    // FULL: the file to decode. TRIMMED_FROM_SERIES: unused — no file I/O.
    std::string filePath;

    // Region parameters are FRAME INDICES into the measured extent
    // (REQ-AM-09): start inclusive, end exclusive; end == 0 or >= extent
    // means "to end". The trim UI converts its seconds-from-start /
    // seconds-from-end offsets to these frames. In FULL mode the region
    // clamps the measurement extent (the facade clamps reads further to the
    // oracle extent when golden.json declares one).
    std::int64_t regionStartFrame = 0;
    std::int64_t regionEndFrame = 0; // 0 = to end

    // Optional oracle extent (OQ-29): golden.json's decoded_sample_count for
    // this file, when the caller is a golden gate. Declared once to the facade
    // so every readWindow clamps to it at any chunk plan. -1 = codec-visible
    // extent only.
    std::int64_t oracleExtentFrames = -1;

    // Band edges from settings (defaults OQ-08).
    spectral::BandFilterConfig bandConfig;

    // Build display STFT spectrum artifact (ADR-0003) during FULL analysis.
    bool computeSpectrum = true;

    // TRIMMED_FROM_SERIES provenance: the source FULL measurement this re-gate
    // derives from (bundle references the same source run, REQ-AM-09).
    std::string sourceMeasurementId;
};

} // namespace mm::engine::analysis
