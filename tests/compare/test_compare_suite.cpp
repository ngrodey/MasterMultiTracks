// tests/compare — unit & golden-album verification for MM-T12 (AlbumModel),
// MM-T15a (AlertEngine), MM-T19a (References), MM-T21 (Palette + AC-VZ-009),
// MM-T23 (AudioPlayer), MM-T27a (Suggestions), MM-T28 (Spot Report), MM-T30 (Diff).
#include "mm/albummodel/AlbumModel.h"
#include "mm/alertengine/AlertEngine.h"
#include "mm/player/AudioPlayer.h"
#include "mm/report/SpotReport.h"
#include "mm/scan/RefreshService.h"
#include "mm/scan/Scan.h"
#include "mm/store/Store.h"
#include "mm/store/Thresholds.h"
#include "mm/ui/palette/Palette.h"

#include <juce_events/juce_events.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

#ifndef MM_FIXTURES_DIR
#error "MM_FIXTURES_DIR must be defined by CMake"
#endif

namespace fs = std::filesystem;

namespace
{
int g_failures = 0;

void check(bool ok, const std::string& msg)
{
    if (!ok)
    {
        ++g_failures;
        std::printf("FAIL: %s\n", msg.c_str());
    }
}

std::string toUtf8(const fs::path& p)
{
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI juceScope;
    const fs::path fixtures = fs::path(
        std::u8string(reinterpret_cast<const char8_t*>(MM_FIXTURES_DIR)));
    auto store = mm::store::Store::open(":memory:");
    const auto thresholds = mm::store::thresholdDefaults();

    // =========================================================================
    // 1. Scan & analyze golden 12-track fixture album (album-loud-quiet-12)
    //    golden.json: mean = -16.38, min = -24.0, max = -11.0, spread = 13.0
    //    predicted_chips_oq10: clip=[track_01], loud=[track_01..03], quiet=[track_10..12]
    // =========================================================================
    mm::scan::ScanOptions sopts;
    sopts.recursive = false;
    sopts.policy = mm::scan::MixedFolderPolicy::analyzeAll;
    const auto sr = mm::scan::scanFolder(toUtf8(fixtures / "album-loud-quiet-12"), sopts);
    check(sr.albums.size() == 1 && sr.albums[0].tracks.size() == 12,
          "scanned 12-track golden album");
    if (sr.albums.empty())
        return 1;

    mm::scan::RefreshOptions ropts;
    ropts.nowMs = 10000;
    const auto rr = mm::scan::analyzeOrRefreshAlbum(store, sr.albums[0], ropts);
    check(rr.measured == 12 && rr.failed == 0, "measured all 12 golden tracks");

    auto snap = mm::albummodel::loadAlbumSnapshot(store, rr.albumId);
    check(snap.stats.valid && snap.stats.includedTracks == 12, "album stats valid (12 included)");
    check(std::fabs(snap.stats.meanIntegratedLufs - (-16.38)) <= 0.15,
          "AC-AM-020: album mean matches golden -16.38 LUFS (got "
              + std::to_string(snap.stats.meanIntegratedLufs) + ")");
    check(std::fabs(snap.stats.spreadLu - 13.0) <= 0.2,
          "AC-AM-021: album spread matches golden 13.0 LU (got "
              + std::to_string(snap.stats.spreadLu) + ")");

    // =========================================================================
    // 2. AlertEngine on 12-track golden album (AC-CC-010)
    // =========================================================================
    mm::alertengine::AlertCounts counts;
    auto alerts = mm::alertengine::evaluateAlbumAlerts(snap, thresholds, &counts);
    std::set<std::string> loudNames, quietNames, clipNames;
    for (std::size_t i = 0; i < snap.tracks.size(); ++i)
    {
        if (alerts[i].loudChip)  loudNames.insert(snap.tracks[i].displayName);
        if (alerts[i].quietChip) quietNames.insert(snap.tracks[i].displayName);
        if (alerts[i].clipChip)  clipNames.insert(snap.tracks[i].displayName);
    }
    check(loudNames == std::set<std::string>({"track_01", "track_02", "track_03"}),
          "AC-CC-010: predicted Loud chips = track_01..03");
    check(quietNames == std::set<std::string>({"track_10", "track_11", "track_12"}),
          "AC-CC-010: predicted Quiet chips = track_10..12");
    check(clipNames == std::set<std::string>({"track_01"}),
          "AC-CC-010: predicted Clip chips = track_01");

    // EC-CC-03: acknowledging Loud on track_01 leaves Clip active; counts exclude acked
    const std::int64_t track01Id = snap.tracks[0].trackId;
    mm::alertengine::toggleAcknowledgement(store, snap, track01Id, "loud", "gain", 11000);
    std::vector<mm::alertengine::AcknowledgedEntry> ackedList;
    mm::alertengine::AlertCounts countsAfterAck;
    auto alertsAfterAck = mm::alertengine::evaluateAlbumAlerts(snap, thresholds, &countsAfterAck, &ackedList);
    check(!alertsAfterAck[0].loudChip && alertsAfterAck[0].clipChip,
          "EC-CC-03: acking Loud on track_01 keeps Clip chip active");
    check(countsAfterAck.loud == 2 && countsAfterAck.clip == 1 && ackedList.size() == 1,
          "AC-WF-008d: alert counts exclude acknowledged alerts");
    // OQ-11 undo ack
    mm::alertengine::toggleAcknowledgement(store, snap, track01Id, "loud", "gain", 11001);

    // =========================================================================
    // 3. Custom Target validation (OQ-13 / AC-CC-009) & Exclusion A/B (AC-CC-014..016)
    // =========================================================================
    check(!mm::albummodel::validateCustomTargetInput("x").ok, "AC-CC-009: reject 'x'");
    check(!mm::albummodel::validateCustomTargetInput("+7").ok, "AC-CC-009: reject '+7'");
    check(!mm::albummodel::validateCustomTargetInput("-55").ok, "AC-CC-009: reject '-55'");
    check(mm::albummodel::validateCustomTargetInput("-16.0").ok, "accept -16.0");

    const double origMean = snap.stats.meanIntegratedLufs;
    mm::albummodel::setTrackExcluded(store, snap, track01Id, true);
    check(snap.stats.includedTracks == 11 && snap.stats.meanIntegratedLufs < origMean,
          "AC-CC-014: excluding loudest track lowers album average");
    mm::albummodel::setAlbumAbExcludeOff(store, snap, true);
    check(snap.stats.includedTracks == 12
              && std::fabs(snap.stats.meanIntegratedLufs - origMean) < 1e-9,
          "AC-CC-015: A/B off restores full-set average bit-identically");
    mm::albummodel::setAlbumAbExcludeOff(store, snap, false);
    mm::albummodel::setTrackExcluded(store, snap, track01Id, false);

    // =========================================================================
    // 4. References never alter main album stats (AC-CC-003 / AC-CC-004)
    // =========================================================================
    const double meanBeforeRef = snap.stats.meanIntegratedLufs;
    const double spreadBeforeRef = snap.stats.spreadLu;
    const std::string refErr = mm::albummodel::addReferenceFromPath(
        store, snap, toUtf8(fixtures / "audio" / "pink_-20lu_stereo.wav"));
    check(refErr.empty() && snap.references.size() == 1, "loaded reference track");
    check(snap.stats.meanIntegratedLufs == meanBeforeRef && snap.stats.spreadLu == spreadBeforeRef,
          "AC-CC-003: main album stats bit-identical after loading reference");
    check(std::fabs(snap.references[0].deltaLufs
                    - (snap.stats.targetLufs - snap.references[0].integratedLufs)) < 1e-9,
          "AC-CC-004: reference delta loudness exact");

    // =========================================================================
    // 5. Mix Suggestions (MM-T27a / AC-WF-010 / AC-WF-011)
    // =========================================================================
    auto alertsClean = mm::alertengine::evaluateAlbumAlerts(snap, thresholds);
    auto sugs0 = mm::alertengine::generateTrackSuggestions(
        snap.tracks[0], snap.stats, alertsClean[0], thresholds, store.suggestionsForTrack(track01Id));
    check(sugs0.size() >= 2, "AC-WF-010: track_01 generates Gain + Clip suggestions");
    mm::alertengine::setSuggestionDismissedState(store, track01Id, rr.runId, "gain", sugs0[0].body, true);
    auto sugs0Dismissed = mm::alertengine::generateTrackSuggestions(
        snap.tracks[0], snap.stats, alertsClean[0], thresholds, store.suggestionsForTrack(track01Id));
    check(sugs0Dismissed[0].dismissed, "AC-WF-011: suggestion dismissal persisted");
    mm::alertengine::setSuggestionDismissedState(store, track01Id, rr.runId, "gain", sugs0[0].body, false);

    // =========================================================================
    // 6. Spot Report HTML & Plain Text (MM-T28 / AC-WF-008b/c/d / EC-WF-06)
    // =========================================================================
    mm::store::SpotRow sp;
    sp.trackId = track01Id;
    sp.tMs = 2500;
    sp.freqHz = 1000.0;
    sp.note = "Check vocal sibilance";
    sp.createdAtMs = 12000;
    store.insertSpot(sp);

    // Acknowledge track_01 Loud again and verify report counts exclude it
    mm::alertengine::toggleAcknowledgement(store, snap, track01Id, "loud", "gain", 12001);
    const auto repData = mm::report::collectSpotReportData(store, snap, thresholds);
    check(repData.alertCounts.loud == 2 && repData.alertCounts.clip == 1,
          "AC-WF-008d: SpotReport counts exclude acknowledged alerts");
    const std::string html = mm::report::renderInteractiveHtml(repData);
    const std::string txt = mm::report::renderPlainText(repData);
    check(html.find("const REPORT_DATA =") != std::string::npos
              && html.find("setFilter('alerts')") != std::string::npos
              && html.find("Check vocal sibilance") != std::string::npos,
          "AC-WF-008b: HTML report embeds JSON, filters, and spot notes");
    check(html.find("http://") == std::string::npos && html.find("https://") == std::string::npos,
          "AC-WF-008b: HTML report has zero network references");
    check(txt.find("Loud: 2") != std::string::npos && txt.find("Check vocal sibilance") != std::string::npos,
          "AC-WF-008c: text report includes exact alert counts and notes");

    // =========================================================================
    // 7. Palettes & Gentle Backdrop Gradient Check (MM-T21 / M3 + 15 Coolors)
    // =========================================================================
    check(mm::ui::palette::stockPalettes().size() == 15, "15 Coolors popular palettes present");
    for (const auto& entry : mm::ui::palette::stockPalettes())
    {
        for (auto mode : { mm::ui::palette::ThemeMode::dark, mm::ui::palette::ThemeMode::light })
        {
            const auto p = mm::ui::palette::resolvePalette(entry.id, mode);
            check(!p.name.empty() && p.djLow != p.djMid && p.djMid != p.djHigh,
                  "Palette resolves distinct 3-band DJ colors");
            check(mm::ui::palette::colorDistanceRgb(p.bgGradientTop, p.bgGradientBottom) <= 0.16,
                  "Whole-app backdrop gradient stops stay subtle (low visual distortion)");
        }
    }
    for (auto mode : { mm::ui::palette::ThemeMode::dark, mm::ui::palette::ThemeMode::light })
    {
        const auto cb = mm::ui::palette::resolvePalette(mm::ui::palette::PaletteId::colorBlind, mode);
        check(mm::ui::palette::contrastRatio(cb.waveQuiet, cb.bgRow) >= 3.0,
              "AC-VZ-009: color-blind quiet >= 3:1 vs row bg");
        check(mm::ui::palette::contrastRatio(cb.waveAverage, cb.bgRow) >= 3.0,
              "AC-VZ-009: color-blind avg >= 3:1 vs row bg");
        check(mm::ui::palette::contrastRatio(cb.waveHot, cb.bgRow) >= 3.0,
              "AC-VZ-009: color-blind hot >= 3:1 vs row bg");
        check(mm::ui::palette::contrastRatio(cb.waveClip, cb.bgRow) >= 3.0,
              "AC-VZ-009: color-blind clip >= 3:1 vs row bg");

        const auto dq = mm::ui::palette::simulateDeuteranopia(cb.waveQuiet);
        const auto da = mm::ui::palette::simulateDeuteranopia(cb.waveAverage);
        const auto dh = mm::ui::palette::simulateDeuteranopia(cb.waveHot);
        const auto dc = mm::ui::palette::simulateDeuteranopia(cb.waveClip);
        check(mm::ui::palette::colorDistanceRgb(dq, da) >= 0.25,
              "AC-VZ-009: deuteranopia quiet vs average separable");
        check(mm::ui::palette::colorDistanceRgb(dq, dh) >= 0.25,
              "AC-VZ-009: deuteranopia quiet vs hot separable");
        check(mm::ui::palette::colorDistanceRgb(dq, dc) >= 0.20,
              "AC-VZ-009: deuteranopia quiet vs clip separable");
    }

    // =========================================================================
    // 8. Recent Albums limit 10 (AC-WF-012)
    // =========================================================================
    for (int i = 1; i <= 12; ++i)
    {
        mm::store::AlbumRow ar;
        ar.name = "Alb" + std::to_string(i);
        ar.folderPath = "C:/dummy/alb_" + std::to_string(i);
        ar.addedAtMs = 20000 + i;
        const auto id = store.insertAlbum(ar);
        store.pushRecentAlbum(id, 10);
    }
    const auto recents = store.recentAlbums(10);
    check(recents.size() == 10, "AC-WF-012: recent albums capped at 10");

    // =========================================================================
    // 9. AudioPlayer load / seek / playhead state (MM-T23 / AC-WF-008 unit half)
    // =========================================================================
    mm::player::AudioPlayer player;
    const bool loaded = player.loadTrack(track01Id, snap.tracks[0].primaryPath);
    check(loaded && player.durationSeconds() > 7.5, "MM-T23: player loads WAV track");
    player.seekSeconds(3.25);
    check(std::fabs(player.positionSeconds() - 3.25) < 0.05, "MM-T23: seek updates position");
    player.pause();
    check(!player.isPlaying(), "MM-T23: pause stops playback");

    // =========================================================================
    // 10. Genre assignment & LUFS average comparison
    // =========================================================================
    {
        mm::albummodel::AlbumSnapshot gsnap;
        gsnap.abExcludeOff = false;

        auto makeTrack = [](std::int64_t id, const std::string& name, const std::string& genre, double lufs, bool excl = false)
        {
            mm::albummodel::TrackView tv;
            tv.trackId = id;
            tv.displayName = name;
            tv.genre = genre;
            tv.excluded = excl;
            tv.full.valid = true;
            tv.full.integratedLufs = lufs;
            tv.full.truePeakDbtp = -1.0;
            tv.full.lraLu = 4.0;
            tv.full.psrDb = 8.0;
            return tv;
        };

        gsnap.tracks.push_back(makeTrack(1, "R1", "Rock", -10.0));
        gsnap.tracks.push_back(makeTrack(2, "R2", "rock", -12.0)); // case-insensitive peer
        gsnap.tracks.push_back(makeTrack(3, "R3", "Rock", -8.0, true)); // excluded from album genre mean
        gsnap.tracks.push_back(makeTrack(4, "J1", "Jazz", -14.0)); // single peer in album -> fallback to lib or benchmark
        gsnap.tracks.push_back(makeTrack(5, "N1", "",     -13.0)); // unassigned

        // Auto mode (album peers >=2 for Rock -> -11.0; Jazz single track falls back to benchmark -15.5)
        gsnap.recompute();
        check(gsnap.genreSummaries.size() == 2, "Genre summaries grouped case-insensitively (Rock + Jazz)");
        check(gsnap.genreSummaries[0].genre == "Rock" && gsnap.genreSummaries[0].trackCount == 3
                  && gsnap.genreSummaries[0].includedCount == 2
                  && std::fabs(gsnap.genreSummaries[0].albumMeanLufs - (-11.0)) < 1e-6,
              "Rock album average ignores excluded track (-11.0 LUFS)");
        check(gsnap.tracks[0].hasGenreComparison && !gsnap.tracks[0].genreAvgFromBenchmark
                  && std::fabs(gsnap.tracks[0].genreDeltaLu - (+1.0)) < 1e-6,
              "R1 compares +1.0 LU vs Rock album mean (-10 vs -11)");
        check(gsnap.tracks[1].hasGenreComparison && std::fabs(gsnap.tracks[1].genreDeltaLu - (-1.0)) < 1e-6,
              "R2 compares -1.0 LU vs Rock album mean (-12 vs -11)");
        check(gsnap.tracks[3].hasGenreComparison && gsnap.tracks[3].genreAvgFromBenchmark
                  && std::fabs(gsnap.tracks[3].genreAvgLufs - (-15.5)) < 1e-6
                  && std::fabs(gsnap.tracks[3].genreDeltaLu - (+1.5)) < 1e-6,
              "Single Jazz track falls back to Jazz benchmark (-15.5 LUFS)");
        check(!gsnap.tracks[4].hasGenreComparison, "Unassigned track has no genre comparison");

        // Cross-album library stat for Jazz overrides benchmark in Auto mode
        gsnap.libraryGenreStats["jazz"] = { -16.0, 5 };
        gsnap.recompute();
        check(!gsnap.tracks[3].genreAvgFromBenchmark
                  && std::fabs(gsnap.tracks[3].genreAvgLufs - (-16.0)) < 1e-6
                  && std::fabs(gsnap.tracks[3].genreDeltaLu - (+2.0)) < 1e-6,
              "Auto mode uses cross-album library Jazz average (-16.0 LUFS, 5 tracks)");

        // Industry Benchmark mode compares Rock against -11.0 even with peers, Jazz against -15.5
        gsnap.genreCompareBasis = mm::albummodel::GenreCompareBasis::industryBenchmark;
        gsnap.recompute();
        check(gsnap.tracks[0].genreAvgFromBenchmark && std::fabs(gsnap.tracks[0].genreRefLufs - (-11.0)) < 1e-6,
              "Industry Benchmark mode uses stock genre reference");

        // B toggle (abExcludeOff = true) includes R3 (-8.0) -> Rock mean = (-10 - 12 - 8)/3 = -10.0
        gsnap.genreCompareBasis = mm::albummodel::GenreCompareBasis::albumGenreOnly;
        gsnap.abExcludeOff = true;
        gsnap.recompute();
        check(gsnap.genreSummaries[0].includedCount == 3
                  && std::fabs(gsnap.genreSummaries[0].albumMeanLufs - (-10.0)) < 1e-6,
              "abExcludeOff includes previously excluded track in Rock genre mean (-10.0 LUFS)");

        // Sorting by genre & genreDelta
        gsnap.sortTracks(mm::albummodel::SortColumn::genre, true);
        check(gsnap.tracks[0].genre == "Jazz" && gsnap.tracks.back().genre.empty(),
              "SortColumn::genre sorts alphabetically with unassigned last");
    }

    if (g_failures == 0)
    {
        std::printf("PASS: compare-suite (AlbumModel, AlertEngine, Palette, Report, Player green)\n");
        return 0;
    }
    std::printf("%d failure(s)\n", g_failures);
    return 1;
}
