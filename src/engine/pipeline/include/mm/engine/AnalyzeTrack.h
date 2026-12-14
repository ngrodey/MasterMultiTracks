// MM-T07 analyze_track() — the pure file->bundle orchestration (REQ-AM-09;
// PLAN §5 card MM-T07). One shape for both modes: FULL decodes via the facade
// and measures everything; TRIMMED_FROM_SERIES re-gates/re-windows from a
// stored FULL bundle with NO decode and NO file I/O (ADR-0003), region
// parameters as frame indices. No exceptions cross the boundary — errors are
// explicit bundle fields.
#pragma once

#include <string>

#include "mm/engine/AnalysisParams.h"
#include "mm/engine/MeasurementBundle.h"

namespace mm::engine::analysis
{

//==============================================================================
// FULL mode: decode (facade, OQ-29 oracle-extent clamp honored via
// params.oracleExtentFrames) -> loudness pass (I/LRA/ST + momentary series) ->
// true-peak tile series (OQ-30/OQ-31) -> band table + band series (REQ-AM-09)
// -> PSR (AC-AM-017). params.regionStartFrame/EndFrame clamp the measured
// extent before measurement, so a region FULL pass and a TRIMMED_FROM_SERIES
// re-gate of the same region agree by construction.
MeasurementBundle analyzeTrack(const AnalysisParams& params);

//==============================================================================
// TRIMMED_FROM_SERIES entry point (REQ-AM-09 / ADR-0003): re-gate/re-window a
// region from a FULL bundle's stored series — zero decode, zero file I/O.
// Region frame indices are relative to the FULL bundle's measured extent.
// integrated re-gates with BS.1770-4 sub-block semantics (OQ-33); true peak is
// max over tiles intersecting the region (OQ-34). Same MeasurementBundle shape.
MeasurementBundle analyzeTrimmedFromSeries(const MeasurementBundle& full,
                                           std::int64_t regionStartFrame,
                                           std::int64_t regionEndFrame,
                                           const std::string& sourceMeasurementId = {});

//==============================================================================
// Engine build identity for bundle provenance (schema §C4 engine_build). Pure
// function of compile-time constants — no wall-clock, no locale (AC-AM-019 /
// "no side channels").
std::string engineBuildId();

//==============================================================================
// Deterministic canonical JSON serialization of a MeasurementBundle (REQ-AM-09
// serialization contract; locale-independent, fixed key order).
std::string serializeBundleJson(const MeasurementBundle& bundle);

} // namespace mm::engine::analysis
