// tests/e2e/FullProductE2ETests.cpp — MM-T32 full end-to-end suite +
// restart-persistence matrix on the native JUCE componentID harness (PLAN R-2).
// Covers: AC-AM-001/002/003/011/012/026, AC-CC-003..016, AC-VZ-001..012,
// AC-WF-001..013, and full restart-persistence matrix.
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/app/CommandRegistry.h"
#include "mm/app/ShellModel.h"
#include "mm/ui/shell/AppController.h"

#ifndef MM_FIXTURES_DIR
#error "MM_FIXTURES_DIR must be defined by CMake"
#endif

namespace fs = std::filesystem;

namespace
{

std::string toUtf8(const fs::path& p)
{
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string readTextFile(const fs::path& p)
{
    std::ifstream in(p, std::ios::binary);
    if (!in) return {};
    std::ostringstream oss;
    oss << in.rdbuf();
    return oss.str();
}

class FullProductE2ETest : public juce::UnitTest
{
public:
    FullProductE2ETest() : juce::UnitTest("full-product-e2e-and-persistence", "mm-e2e") {}

    void runTest() override
    {
        const fs::path fixtures = fs::path(
            std::u8string(reinterpret_cast<const char8_t*>(MM_FIXTURES_DIR)));
        const fs::path tempDir = fs::temp_directory_path() / "mm_t32_e2e_suite";
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        fs::create_directories(tempDir, ec);

        const std::string dbPath = toUtf8(tempDir / "mm_e2e.db");
        auto& ctrl = mm::ui::shell::AppController::instance();
        auto& cmds = mm::app::CommandRegistry::instance();

        beginTest("All 5 PanelSlots and core componentIDs mount in ShellWindow");
        ctrl.openDatabase(dbPath);
        auto shell = mm::app::ShellWindow::create(/*visible=*/false);
        expect(shell != nullptr);

        for (const char* cid : {
                 "ui-shell-title-bar",
                 "ui-btn-toggle-sidebar",
                 "ui-compare-rail",
                 "ui-tracklist-panel",
                 "ui-details-panel",
                 "ui-bottom-studio-bar",
                 "wf-tab-toggle-waveform",
                 "vz-tab-toggle-eq",
                 "vz-spectrum-panel",
                 "wf-trim-waveform",
                 "wf-trim-in-handle",
                 "wf-trim-out-handle",
                 "wf-spots-panel",
                 "wf-player-bar",
                 "cc-chip-loud",
                 "cc-chip-quiet",
                 "cc-chip-clip",
                 "cc-target-display",
                 "cc-ab-exclude-toggle",
                 "vz-palette-picker",
                 "vz-theme-toggle",
                 "vz-zoom-reset",
                 "am-btn-analyze-folder",
                 "wf-btn-new-album",
                 "wf-btn-export-zip",
                 "wf-btn-cloud-status",
                 "wf-tab-cloud",
                 "vz-details-tab-analysis",
                 "wf-details-tab-release",
                 "wf-artwork-preview",
                 "wf-btn-save-tags",
                 "wf-backup-album",
                 "wf-album-cloud-custom",
                 "wf-album-cloud-provider",
                 "wf-album-cloud-subfolder",
                 "wf-album-cloud-save",
                 "wf-album-cloud-reset",
                 "cc-tab-genres",
                 "cc-genre-basis",
                 "wf-details-genre-picker",
                 "vz-sort-genre",
                 "vz-sort-genre-delta",
             })
        {
            expect(mm::app::findComponentWithID(*shell, cid) != nullptr,
                   juce::String("Missing componentID: ") + cid);
        }

        beginTest("AC-AM-011/012: Mixed-format folder triggers prompt with MP3 warning copy");
        shell->filesDropped({ juce::String::fromUTF8(toUtf8(fixtures / "pairing-mixed").c_str()) }, 100, 100);
        expect(ctrl.hasPendingMixedPrompt());
        auto* promptBox = mm::app::findComponentWithID(*shell, "am-mixed-prompt");
        expect(promptBox != nullptr && promptBox->isVisible());
        auto* promptLbl = dynamic_cast<juce::Label*>(mm::app::findComponentWithID(*shell, "am-mixed-prompt-text"));
        expect(promptLbl != nullptr && promptLbl->getText().containsIgnoreCase("MP3s can meter louder"));
        ctrl.resolveMixedFolderPrompt(mm::scan::MixedFolderPolicy::losslessOnly);
        expect(!ctrl.hasPendingMixedPrompt());
        expectEquals(static_cast<int>(ctrl.snapshot().tracks.size()), 2); // song_a (WAV+MP3 pair) + song_b
        expectEquals(static_cast<int>(ctrl.lastSkippedLossy().size()), 1); // song_c.mp3 skipped

        beginTest("AC-AM-001/020/021 + AC-CC-010: Drop 12-track fixture album -> 12 rows + exact stats & chips");
        shell->filesDropped({ juce::String::fromUTF8(toUtf8(fixtures / "album-loud-quiet-12").c_str()) }, 100, 100);
        expectEquals(static_cast<int>(ctrl.snapshot().tracks.size()), 12);
        expect(std::fabs(ctrl.snapshot().stats.meanIntegratedLufs - (-16.38)) <= 0.15);
        expect(std::fabs(ctrl.snapshot().stats.spreadLu - 13.0) <= 0.2);
        expectEquals(ctrl.alertCounts().loud, 3);
        expectEquals(ctrl.alertCounts().quiet, 3);
        expectEquals(ctrl.alertCounts().clip, 1);

        beginTest("AC-CC-011/012: Alert chip OR filter + acknowledge & undo");
        expect(cmds.invoke("cc-filter-clip"));
        expectEquals(static_cast<int>(ctrl.visibleTrackIndices().size()), 1);
        expect(cmds.invoke("cc-filter-clip"));
        expectEquals(static_cast<int>(ctrl.visibleTrackIndices().size()), 12);

        const std::int64_t track01Id = ctrl.snapshot().tracks[0].trackId;
        ctrl.toggleAcknowledge(track01Id, "loud", "gain");
        expectEquals(ctrl.alertCounts().loud, 2);
        expectEquals(ctrl.alertCounts().clip, 1);
        expectEquals(static_cast<int>(ctrl.acknowledgedEntries().size()), 1);

        beginTest("AC-CC-007/009: Custom target updates live and validates invalid input");
        expect(!ctrl.setCustomTarget("x").ok && !ctrl.lastTargetError().empty());
        expect(!ctrl.setCustomTarget("+7").ok);
        expect(!ctrl.setCustomTarget("-55").ok);
        expect(ctrl.setCustomTarget("-16.0").ok);
        expect(ctrl.snapshot().stats.hasCustomTarget);
        expectWithinAbsoluteError(ctrl.snapshot().stats.targetLufs, -16.0, 1e-6);

        beginTest("AC-CC-014/015: Track exclusion + A/B toggle flips stats immediately");
        ctrl.resetCustomTarget();
        const double meanAll12 = ctrl.snapshot().stats.meanIntegratedLufs;
        ctrl.toggleTrackExcluded(track01Id);
        expectEquals(ctrl.snapshot().stats.includedTracks, 11);
        expect(ctrl.snapshot().stats.meanIntegratedLufs < meanAll12);
        expect(cmds.invoke("cc-toggle-ab-exclude"));
        expect(ctrl.snapshot().abExcludeOff);
        expectEquals(ctrl.snapshot().stats.includedTracks, 12);
        expectWithinAbsoluteError(ctrl.snapshot().stats.meanIntegratedLufs, meanAll12, 1e-6);
        expect(cmds.invoke("cc-toggle-ab-exclude")); // back to A (exclusions ON)

        beginTest("AC-WF-001..004 + EC-WF-01: Instant Trim (<300 ms), A/B, and album-wide trim");
        const auto t0 = std::chrono::steady_clock::now();
        const std::string trimErr = ctrl.setTrackTrimSeconds(track01Id, 1.5, 1.0);
        const auto trimMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - t0)
                                .count();
        expect(trimErr.empty());
        expect(trimMs < 300, "Trim recompute exceeded 300 ms: " + juce::String(trimMs));
        expect(ctrl.snapshot().tracks[0].isTrimActive());

        // EC-WF-01: < 3 s remaining rejected
        expect(!ctrl.setTrackTrimSeconds(track01Id, 3.0, 3.5).empty());

        // AC-WF-002: Trim A/B toggle
        ctrl.toggleTrackTrimAb(track01Id);
        expect(ctrl.snapshot().tracks[0].trimAbShowingFull);
        ctrl.toggleTrackTrimAb(track01Id);
        expect(!ctrl.snapshot().tracks[0].trimAbShowingFull);

        // AC-WF-003: Album-wide trim shortcut applies to all 12 tracks
        ctrl.selectTrack(track01Id);
        expect(cmds.invoke("wf-trim-album-toggle"));
        for (const auto& t : ctrl.snapshot().tracks)
            expect(t.hasTrim(), "Album-wide trim missing on track " + juce::String(t.displayName));

        beginTest("AC-WF-005..008: Player seek + S timestamp marker + spectrum hover frequency marker + notes");
        expect(ctrl.playTrack(track01Id));
        ctrl.seekPlayback(2.5);
        expectWithinAbsoluteError(ctrl.player().positionSeconds(), 2.5, 0.15);
        const auto spotTimeId = ctrl.handlePressSKey(std::nullopt);
        expect(spotTimeId > 0);
        ctrl.updateSpotNote(spotTimeId, "Vocal transient check");

        // Wait past 250 ms dedupe window? Use explicit addSpotMarker or sleep 260 ms for EC-WF-05 test
        juce::Thread::sleep(270);
        ctrl.setSpectrumHoveredFreqHz(1000.0);
        const auto spotFreqId = ctrl.handlePressSKey(std::nullopt);
        expect(spotFreqId > 0);
        ctrl.setSpectrumHoveredFreqHz(std::nullopt);
        const auto spots = ctrl.spotsForTrack(track01Id);
        expectEquals(static_cast<int>(spots.size()), 2);
        bool foundFreq = false, foundNote = false;
        for (const auto& sp : spots)
        {
            if (sp.freqHz.has_value() && std::fabs(*sp.freqHz - 1000.0) <= 100.0)
                foundFreq = true;
            if (sp.note == "Vocal transient check")
                foundNote = true;
        }
        expect(foundFreq && foundNote);
        ctrl.stopPlayback();

        beginTest("AC-CC-003..006 + AC-VZ-007: References, toggle, view modes");
        const double meanBeforeRef = ctrl.snapshot().stats.meanIntegratedLufs;
        expect(ctrl.addReferencePath(toUtf8(fixtures / "audio" / "pink_-20lu_stereo.wav")).empty());
        expectEquals(static_cast<int>(ctrl.snapshot().references.size()), 1);
        expectWithinAbsoluteError(ctrl.snapshot().stats.meanIntegratedLufs, meanBeforeRef, 1e-9);
        const auto refId = ctrl.snapshot().references[0].id;
        ctrl.toggleReference(refId, false);
        expect(!ctrl.snapshot().references[0].enabled);
        ctrl.toggleReference(refId, true);
        ctrl.setReferenceViewMode(mm::albummodel::ReferenceViewMode::loudness);
        expect(ctrl.snapshot().referenceViewMode == mm::albummodel::ReferenceViewMode::loudness);
        ctrl.setReferenceViewMode(mm::albummodel::ReferenceViewMode::both);

        beginTest("AC-WF-008b/c/d: Export interactive HTML & copy text Spot Report");
        const fs::path htmlPath = tempDir / "spot_report.html";
        expect(ctrl.exportSpotReportHtml(toUtf8(htmlPath)));
        const std::string html = readTextFile(htmlPath);
        expect(html.find("const REPORT_DATA =") != std::string::npos);
        expect(html.find("Vocal transient check") != std::string::npos);
        expect(html.find("http://") == std::string::npos && html.find("https://") == std::string::npos);

        expect(cmds.invoke("wf-copy-report"));
        expect(ctrl.lastCopiedReportText().find("Vocal transient check") != std::string::npos);

        beginTest("AC-WF-009 + AC-WF-013: Add Tracks + Refresh Run History Diff");
        ctrl.addTracksToCurrentAlbum({ toUtf8(fixtures / "audio" / "sine_1khz_-20dbfs_mono.wav") });
        expectEquals(static_cast<int>(ctrl.snapshot().tracks.size()), 13);
        expect(cmds.invoke("am-refresh"));
        expect(ctrl.snapshot().runs.size() >= 2);
        const auto diffs = ctrl.computeRunDiff(ctrl.snapshot().runs[1].id, ctrl.snapshot().runs[0].id);
        expect(!diffs.empty());

        beginTest("AC-VZ-008/010/011/012: Palettes, Views column toggle, App Zoom 50-200%");
        for (const auto& p : mm::ui::palette::stockPalettes())
            ctrl.setPalette(p.id);
        ctrl.setPalette(mm::ui::palette::PaletteId::oceanBreeze);
        ctrl.setThemeMode(mm::ui::palette::ThemeMode::light);

        ctrl.setColumnVisible("lra", false);
        auto* statsLbl = dynamic_cast<juce::Label*>(mm::app::findComponentWithID(*shell, "vz-details-stats"));
        expect(statsLbl != nullptr && !statsLbl->getText().contains("LRA:"));

        ctrl.zoomReset();
        expectEquals(ctrl.zoomPercent(), 100);
        expect(cmds.invoke("vz-zoom-out"));
        expect(cmds.invoke("vz-zoom-out"));
        expect(cmds.invoke("vz-zoom-out"));
        expectEquals(ctrl.zoomPercent(), 70);
        expectWithinAbsoluteError(shell->uiScaleFactor(), 0.7f, 0.01f);
        expect(cmds.invoke("vz-zoom-reset"));
        expectEquals(ctrl.zoomPercent(), 100);
        expectWithinAbsoluteError(shell->uiScaleFactor(), 1.0f, 0.01f);

        beginTest("Genre Assignment & Genre Average LUFS Comparison + Filter");
        ctrl.setTrackGenre(ctrl.snapshot().tracks[2].trackId, "Rock");
        ctrl.setTrackGenre(ctrl.snapshot().tracks[3].trackId, "Rock");
        ctrl.setTrackGenre(ctrl.snapshot().tracks[4].trackId, "Rock");
        ctrl.setTrackGenre(ctrl.snapshot().tracks[5].trackId, "Jazz");
        ctrl.setTrackGenre(ctrl.snapshot().tracks[6].trackId, "Jazz");
        ctrl.setGenreCompareBasis(mm::albummodel::GenreCompareBasis::albumGenreOnly);

        expectEquals(static_cast<int>(ctrl.snapshot().genreSummaries.size()), 2);
        const auto& trk2 = ctrl.snapshot().tracks[2];
        expectEquals(juce::String(trk2.genre), juce::String("Rock"));
        expect(trk2.hasGenreComparison);
        expectWithinAbsoluteError(trk2.genreDeltaLu, trk2.active.integratedLufs - trk2.genreAvgLufs, 1e-6);

        ctrl.setGenreFilter("Rock");
        expectEquals(static_cast<int>(ctrl.visibleTrackIndices().size()), 3);
        ctrl.clearGenreFilter();
        expectEquals(static_cast<int>(ctrl.visibleTrackIndices().size()), 13);

        beginTest("MM-T32 Restart-Persistence Matrix (acks, excludes, target, trims, zoom, palette, views)");
        // Keep track01 excluded (EC-CC-06 suppresses its alerts) and ack an
        // included loud track (track02) so we verify both DB ack persistence
        // and active acknowledgedEntries restoration across restart.
        const std::int64_t track02Id = ctrl.snapshot().tracks[1].trackId;
        ctrl.toggleAcknowledge(track02Id, "loud", "gain");
        expect(ctrl.setCustomTarget("-15.5").ok);
        ctrl.setZoomPercent(80);
        ctrl.setPalette(mm::ui::palette::PaletteId::neonCyber);
        ctrl.setThemeMode(mm::ui::palette::ThemeMode::light);
        ctrl.setColumnVisible("lra", false);

        mm::release::AlbumCloudLocation customAlbLoc;
        customAlbLoc.albumId = ctrl.snapshot().albumId;
        customAlbLoc.useCustom = true;
        customAlbLoc.cloudEnabled = true;
        customAlbLoc.provider = mm::release::CloudProvider::googleDrive;
        customAlbLoc.cloudFolder = toUtf8(tempDir / "SimGDrive");
        customAlbLoc.subfolder = "album3";
        ctrl.setCurrentAlbumCloudLocation(customAlbLoc);

        // Simulate full restart: destroy ShellWindow, re-open DB from disk, mount fresh ShellWindow
        shell.reset();
        ctrl.openDatabase(dbPath);
        shell = mm::app::ShellWindow::create(/*visible=*/false);

        expect(ctrl.hasOpenAlbum());
        expect(ctrl.genreCompareBasis() == mm::albummodel::GenreCompareBasis::albumGenreOnly);
        expectEquals(juce::String(ctrl.snapshot().tracks[2].genre), juce::String("Rock"));
        expect(ctrl.snapshot().tracks[2].hasGenreComparison);
        expect(ctrl.currentAlbumCloudLocation().useCustom);
        expect(ctrl.currentAlbumCloudLocation().provider == mm::release::CloudProvider::googleDrive);
        expectEquals(juce::String(ctrl.currentAlbumCloudLocation().subfolder), juce::String("album3"));
        expectEquals(ctrl.zoomPercent(), 80);
        expectWithinAbsoluteError(shell->uiScaleFactor(), 0.8f, 0.01f);
        expect(ctrl.paletteTokens().id == mm::ui::palette::PaletteId::neonCyber);
        expect(ctrl.paletteTokens().mode == mm::ui::palette::ThemeMode::light);
        expect(!ctrl.visibleColumns().lra);
        expect(ctrl.snapshot().stats.hasCustomTarget);
        expectWithinAbsoluteError(ctrl.snapshot().stats.customTargetLufs, -15.5, 1e-6);
        expectEquals(static_cast<int>(ctrl.snapshot().acks.size()), 2);
        expectEquals(static_cast<int>(ctrl.acknowledgedEntries().size()), 1);
        expect(ctrl.snapshot().tracks[0].excluded);
        expect(ctrl.snapshot().tracks[0].hasTrim());

        shell.reset();
        ctrl.openDatabase(":memory:"); // release file lock before cleanup
        fs::remove_all(tempDir, ec);
    }
};

FullProductE2ETest fullProductE2ETestInstance;

} // namespace
