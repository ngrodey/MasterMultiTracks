// src/report — MM-T28 Spot Report exporter (PLAN §5 card MM-T28; spec WF
// REQ-WF-04, AC-WF-008b/c/d, EC-WF-06, OQ-21).
//
// Produces:
//  1) Standalone self-contained interactive HTML (embedded JSON + vanilla JS
//     filters by alerts/notes, ZERO network/CDN references).
//  2) Plain-text / Markdown report suitable for clipboard paste.
// Works completely offline even if source audio files are missing from disk.
#pragma once

#include <string>
#include <vector>

#include "mm/albummodel/AlbumModel.h"
#include "mm/alertengine/AlertEngine.h"
#include "mm/store/Store.h"
#include "mm/store/Thresholds.h"

namespace mm::report
{

struct SpotReportData
{
    albummodel::AlbumSnapshot snapshot;
    std::vector<alertengine::TrackAlerts> alerts;
    alertengine::AlertCounts alertCounts; // excludes acknowledged alerts (AC-WF-008d)
    std::vector<store::SpotRow> spots;
    std::vector<alertengine::MixSuggestion> suggestions; // non-dismissed only
};

// Gather all stored snapshot data for an album (no audio decode, works if files missing).
SpotReportData collectSpotReportData(store::Store& store,
                                     const albummodel::AlbumSnapshot& snap,
                                     const store::ThresholdConfig& thresholds);

// Render self-contained interactive HTML with embedded JSON + client-side filters.
// Zero external URLs / CDN links (enforced by test).
std::string renderInteractiveHtml(const SpotReportData& data);

// Render plain-text / Markdown summary for clipboard paste (AC-WF-008c).
std::string renderPlainText(const SpotReportData& data);

} // namespace mm::report
