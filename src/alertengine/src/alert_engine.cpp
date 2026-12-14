// src/alertengine — MM-T15a + MM-T27a implementation.
#include "mm/alertengine/AlertEngine.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace mm::alertengine
{
namespace
{
bool isAcked(const std::vector<store::AckRow>& acks,
             std::int64_t trackId,
             const std::string& kind,
             const std::string& col)
{
    for (const auto& a : acks)
        if (a.trackId == trackId && a.alertKind == kind && a.column == col)
            return true;
    return false;
}

std::string fmtSigned(double v, int prec = 1)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%+.*f", prec, v);
    return std::string(buf);
}

std::string fmtVal(double v, int prec = 1)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", prec, v);
    return std::string(buf);
}
} // namespace

TrackAlerts evaluateTrackAlerts(const albummodel::TrackView& tv,
                                const albummodel::AlbumStats& stats,
                                bool abExcludeOff,
                                const std::vector<store::AckRow>& acks,
                                const store::ThresholdConfig& thresholds)
{
    TrackAlerts out;
    out.trackId = tv.trackId;

    if (tv.missing || !tv.active.valid)
        return out;

    // EC-CC-07: all tracks excluded -> stats invalid, alerts suppressed.
    if (!stats.valid && !stats.hasCustomTarget)
    {
        out.suppressedByExclusion = true;
        return out;
    }

    // EC-CC-06: excluded track when A/B is in state A has its chips suppressed/grayed out.
    if (tv.excluded && !abExcludeOff)
    {
        out.suppressedByExclusion = true;
        return out;
    }

    const bool isSilence = tv.active.integratedLufs <= -99.0; // EC-WF-02
    const double gainDelta = tv.gainOffsetLu;

    if (!isSilence)
    {
        if (gainDelta >= thresholds.loudDeltaLU - 1e-9)
            out.rawLoud = true;
        if (gainDelta <= -thresholds.quietDeltaLU + 1e-9)
            out.rawQuiet = true;
        if (tv.active.truePeakDbtp >= thresholds.clipDbtp - 1e-9)
            out.rawClip = true;
    }

    if (stats.valid && stats.bandMeansDb[1] > -199.5 && tv.active.bandsDb[1] > -199.5
        && std::fabs(tv.bandDeltasDb[1]) >= thresholds.bandDriftDb - 1e-9)
    {
        out.rawBass = true;
    }
    if (stats.valid && stats.bandMeansDb[0] > -199.5 && tv.active.bandsDb[0] > -199.5
        && std::fabs(tv.bandDeltasDb[0]) >= thresholds.bandDriftDb - 1e-9)
    {
        out.rawSub = true;
    }

    out.ackLoud = out.rawLoud && isAcked(acks, tv.trackId, "loud", "gain");
    out.ackQuiet = out.rawQuiet && isAcked(acks, tv.trackId, "quiet", "gain");
    out.ackClip = out.rawClip && isAcked(acks, tv.trackId, "clip", "gain");
    const std::string bassKind = tv.bandDeltasDb[1] >= 0.0 ? "loud" : "quiet";
    const std::string subKind = tv.bandDeltasDb[0] >= 0.0 ? "loud" : "quiet";
    out.ackBass = out.rawBass && (isAcked(acks, tv.trackId, bassKind, "bass")
                                  || isAcked(acks, tv.trackId, "loud", "bass")
                                  || isAcked(acks, tv.trackId, "quiet", "bass"));
    out.ackSub = out.rawSub && (isAcked(acks, tv.trackId, subKind, "sub")
                                || isAcked(acks, tv.trackId, "loud", "sub")
                                || isAcked(acks, tv.trackId, "quiet", "sub"));

    out.loudChip = out.rawLoud && !out.ackLoud;
    out.quietChip = out.rawQuiet && !out.ackQuiet;
    out.clipChip = out.rawClip && !out.ackClip;
    out.gainColored = out.loudChip || out.quietChip;
    out.bassColored = out.rawBass && !out.ackBass;
    out.subColored = out.rawSub && !out.ackSub;

    if (out.ackLoud)
        out.acknowledgedEntries.push_back({ tv.trackId, tv.displayName, "loud", "gain",
                                            "Loud " + fmtSigned(gainDelta) + " LU" });
    if (out.ackQuiet)
        out.acknowledgedEntries.push_back({ tv.trackId, tv.displayName, "quiet", "gain",
                                            "Quiet " + fmtSigned(gainDelta) + " LU" });
    if (out.ackClip)
        out.acknowledgedEntries.push_back({ tv.trackId, tv.displayName, "clip", "gain",
                                            "Clip " + fmtVal(tv.active.truePeakDbtp) + " dBTP" });
    if (out.ackBass)
        out.acknowledgedEntries.push_back({ tv.trackId, tv.displayName, bassKind, "bass",
                                            "Bass " + fmtSigned(tv.bandDeltasDb[1]) + " dB" });
    if (out.ackSub)
        out.acknowledgedEntries.push_back({ tv.trackId, tv.displayName, subKind, "sub",
                                            "Sub " + fmtSigned(tv.bandDeltasDb[0]) + " dB" });

    return out;
}

std::vector<TrackAlerts> evaluateAlbumAlerts(const albummodel::AlbumSnapshot& snap,
                                             const store::ThresholdConfig& thresholds,
                                             AlertCounts* countsOut,
                                             std::vector<AcknowledgedEntry>* allAckedOut)
{
    AlertCounts counts;
    std::vector<TrackAlerts> all;
    all.reserve(snap.tracks.size());

    for (const auto& t : snap.tracks)
    {
        auto ta = evaluateTrackAlerts(t, snap.stats, snap.abExcludeOff, snap.acks, thresholds);
        if (ta.loudChip) ++counts.loud;
        if (ta.quietChip) ++counts.quiet;
        if (ta.clipChip) ++counts.clip;
        if (ta.bassColored) ++counts.bass;
        if (ta.subColored) ++counts.sub;
        if (allAckedOut != nullptr)
        {
            allAckedOut->insert(allAckedOut->end(),
                                ta.acknowledgedEntries.begin(),
                                ta.acknowledgedEntries.end());
        }
        all.push_back(std::move(ta));
    }
    if (countsOut != nullptr)
        *countsOut = counts;
    return all;
}

bool matchesAlertFilter(const TrackAlerts& alerts, bool filterLoud, bool filterQuiet, bool filterClip) noexcept
{
    if (!filterLoud && !filterQuiet && !filterClip)
        return true;
    return (filterLoud && alerts.loudChip)
           || (filterQuiet && alerts.quietChip)
           || (filterClip && alerts.clipChip);
}

void toggleAcknowledgement(store::Store& store,
                           albummodel::AlbumSnapshot& snap,
                           std::int64_t trackId,
                           const std::string& alertKind,
                           const std::string& column,
                           std::int64_t nowMs)
{
    const bool already = isAcked(snap.acks, trackId, alertKind, column);
    if (already)
    {
        store.clearAck(trackId, alertKind, column);
    }
    else
    {
        const std::int64_t ts = nowMs > 0
                                    ? nowMs
                                    : std::chrono::duration_cast<std::chrono::milliseconds>(
                                          std::chrono::system_clock::now().time_since_epoch())
                                          .count();
        store.setAck(trackId, alertKind, column, ts);
    }

    snap.acks.clear();
    for (const auto& t : snap.tracks)
    {
        const auto a = store.acksForTrack(t.trackId);
        snap.acks.insert(snap.acks.end(), a.begin(), a.end());
    }
}

std::vector<MixSuggestion> generateTrackSuggestions(const albummodel::TrackView& tv,
                                                    const albummodel::AlbumStats& stats,
                                                    const TrackAlerts& alerts,
                                                    const store::ThresholdConfig& thresholds,
                                                    const std::vector<store::SuggestionRow>& persisted)
{
    std::vector<MixSuggestion> out;
    if (tv.missing || !tv.active.valid || alerts.suppressedByExclusion)
        return out;

    auto findPersisted = [&](const std::string& kind) -> const store::SuggestionRow*
    {
        for (auto it = persisted.rbegin(); it != persisted.rend(); ++it)
            if (it->trackId == tv.trackId && it->kind == kind)
                return &(*it);
        return nullptr;
    };

    auto push = [&](const std::string& kind, const std::string& body)
    {
        MixSuggestion ms;
        ms.trackId = tv.trackId;
        ms.ruleKind = kind;
        ms.body = body;
        if (const auto* p = findPersisted(kind))
        {
            ms.dismissed = p->dismissed;
            ms.persistedId = p->id;
        }
        out.push_back(std::move(ms));
    };

    const std::string targetLabel = stats.hasCustomTarget ? "custom target" : "album average";

    if (alerts.loudChip)
    {
        push("gain", "Loudness is " + fmtSigned(tv.gainOffsetLu) + " LU vs " + targetLabel
                         + " — consider lowering gain by " + fmtVal(std::fabs(tv.gainOffsetLu)) + " dB.");
    }
    else if (alerts.quietChip)
    {
        push("gain", "Loudness is " + fmtSigned(tv.gainOffsetLu) + " LU vs " + targetLabel
                         + " — consider raising gain by " + fmtVal(std::fabs(tv.gainOffsetLu)) + " dB.");
    }

    if (alerts.clipChip)
    {
        push("clip", "True peak reaches " + fmtVal(tv.active.truePeakDbtp, 2)
                         + " dBTP (threshold " + fmtVal(thresholds.clipDbtp, 1)
                         + " dBTP) — add a true-peak limiter ceiling around -1.0 dBTP.");
    }

    if (alerts.bassColored)
    {
        const double d = tv.bandDeltasDb[1];
        push("bass", "Bass (60-250 Hz) is " + fmtSigned(d) + " dB vs album average — "
                         + (d > 0 ? "consider gently cutting low-end mud." : "consider boosting low-end weight."));
    }

    if (alerts.subColored)
    {
        const double d = tv.bandDeltasDb[0];
        push("sub", "Sub (20-60 Hz) is " + fmtSigned(d) + " dB vs album average — "
                        + (d > 0 ? "check sub-bass headroom or high-pass filter." : "check sub-bass foundation."));
    }

    // OQ-26: LRA outlier > album LRA mean + 4.0 LU
    if (stats.valid && tv.active.lraLu > stats.meanLraLu + 4.0)
    {
        const double d = tv.active.lraLu - stats.meanLraLu;
        push("lra", "Dynamics range (LRA " + fmtVal(tv.active.lraLu) + " LU) is "
                        + fmtSigned(d) + " LU wider than album average — check quiet sections for streaming consistency.");
    }

    return out;
}

void setSuggestionDismissedState(store::Store& store,
                                 std::int64_t trackId,
                                 std::int64_t runId,
                                 const std::string& ruleKind,
                                 const std::string& body,
                                 bool dismissed)
{
    const auto existing = store.suggestionsForTrack(trackId);
    for (auto it = existing.rbegin(); it != existing.rend(); ++it)
    {
        if (it->kind == ruleKind)
        {
            store.setSuggestionDismissed(it->id, dismissed);
            return;
        }
    }
    store::SuggestionRow sr;
    sr.trackId = trackId;
    sr.runId = runId;
    sr.kind = ruleKind;
    sr.body = body;
    sr.dismissed = dismissed;
    store.insertSuggestion(sr);
}

} // namespace mm::alertengine
