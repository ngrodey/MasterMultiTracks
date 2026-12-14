// src/alertengine — MM-T15a alert engine + MM-T27a mix-suggestions rule engine
// (PLAN §5; specs CC REQ-CC-04/05, AC-CC-010..013, EC-CC-03..08; WF REQ-WF-06,
// AC-WF-010/011, OQ-26). Pure derived computation over resolved AlbumSnapshot.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "mm/albummodel/AlbumModel.h"
#include "mm/store/Store.h"
#include "mm/store/Thresholds.h"

namespace mm::alertengine
{

struct AcknowledgedEntry
{
    std::int64_t trackId = 0;
    std::string trackName;
    std::string alertKind; // loud | quiet | clip
    std::string column;    // gain | bass | sub
    std::string detail;
};

struct TrackAlerts
{
    std::int64_t trackId = 0;
    bool suppressedByExclusion = false; // EC-CC-06: excluded when A/B is in A

    // Raw triggered states (before acknowledgement)
    bool rawLoud = false;
    bool rawQuiet = false;
    bool rawClip = false;
    bool rawBass = false;
    bool rawSub = false;

    // Acknowledged flags (per track + alertKind + column)
    bool ackLoud = false;
    bool ackQuiet = false;
    bool ackClip = false;
    bool ackBass = false;
    bool ackSub = false;

    // Active (unacknowledged & not suppressed) display flags
    bool loudChip = false;
    bool quietChip = false;
    bool clipChip = false;
    bool gainColored = false;
    bool bassColored = false;
    bool subColored = false;

    std::vector<AcknowledgedEntry> acknowledgedEntries;

    bool hasAnyActiveChip() const noexcept { return loudChip || quietChip || clipChip; }
};

struct AlertCounts
{
    int loud = 0;
    int quiet = 0;
    int clip = 0;
    int bass = 0;
    int sub = 0;
    int totalChips() const noexcept { return loud + quiet + clip; }
};

struct MixSuggestion
{
    std::int64_t trackId = 0;
    std::string ruleKind; // gain | clip | bass | sub | lra
    std::string body;
    bool dismissed = false;
    std::int64_t persistedId = 0;
};

// Pure evaluation of alerts for one track (AC-CC-010, EC-CC-03..06).
TrackAlerts evaluateTrackAlerts(const albummodel::TrackView& tv,
                                const albummodel::AlbumStats& stats,
                                bool abExcludeOff,
                                const std::vector<store::AckRow>& acks,
                                const store::ThresholdConfig& thresholds);

// Evaluate all tracks in an AlbumSnapshot + aggregate unacknowledged alert counts (AC-WF-008d).
std::vector<TrackAlerts> evaluateAlbumAlerts(const albummodel::AlbumSnapshot& snap,
                                             const store::ThresholdConfig& thresholds,
                                             AlertCounts* countsOut = nullptr,
                                             std::vector<AcknowledgedEntry>* allAckedOut = nullptr);

// OR filter across active alert chips (AC-CC-011). When all three booleans are false, matches all.
bool matchesAlertFilter(const TrackAlerts& alerts, bool filterLoud, bool filterQuiet, bool filterClip) noexcept;

// Acknowledge or un-acknowledge a track alert in SQLite + refresh snapshot acks (OQ-11 / AC-CC-012).
void toggleAcknowledgement(store::Store& store,
                           albummodel::AlbumSnapshot& snap,
                           std::int64_t trackId,
                           const std::string& alertKind,
                           const std::string& column,
                           std::int64_t nowMs = 0);

// MM-T27a: Deterministic mix suggestions per track (OQ-26 / AC-WF-010).
std::vector<MixSuggestion> generateTrackSuggestions(const albummodel::TrackView& tv,
                                                    const albummodel::AlbumStats& stats,
                                                    const TrackAlerts& alerts,
                                                    const store::ThresholdConfig& thresholds,
                                                    const std::vector<store::SuggestionRow>& persisted);

// Dismiss or restore a suggestion in SQLite (AC-WF-011).
void setSuggestionDismissedState(store::Store& store,
                                 std::int64_t trackId,
                                 std::int64_t runId,
                                 const std::string& ruleKind,
                                 const std::string& body,
                                 bool dismissed);

} // namespace mm::alertengine
