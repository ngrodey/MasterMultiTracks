// src/ui/shell — Shared application controller & state hub (MM-T11..T30).
// Bridges SQLite Store, Scanner/RefreshService, AlbumModel, AlertEngine,
// PaletteTokens, SpotReport, and AudioPlayer to all 5 PanelSlot UI views.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <juce_gui_basics/juce_gui_basics.h>

#include "mm/albummodel/AlbumModel.h"
#include "mm/alertengine/AlertEngine.h"
#include "mm/player/AudioPlayer.h"
#include "mm/release/AlbumBackup.h"
#include "mm/release/AlbumPackager.h"
#include "mm/release/CloudStorage.h"
#include "mm/release/ReleaseMetadata.h"
#include "mm/report/SpotReport.h"
#include "mm/scan/RefreshService.h"
#include "mm/scan/Scan.h"
#include "mm/store/Store.h"
#include "mm/store/Thresholds.h"
#include "mm/ui/palette/Palette.h"

namespace mm::ui::shell
{

struct VisibleColumns
{
    bool lufs = true;
    bool gain = true;
    bool genre = true;
    bool genreDelta = true;
    bool truePeak = true;
    bool lra = true;
    bool psr = true;
    bool sub = true;
    bool bass = true;
    bool lowMid = true;
    bool highMid = true;
    bool high = true;
};

struct RecentAlbumInfo
{
    std::int64_t albumId = 0;
    std::string name;
    std::string folderPath;
    bool pathMissing = false;
};

class AppController
{
public:
    class Listener
    {
    public:
        virtual ~Listener() = default;
        virtual void onAppStateChanged() = 0;
    };

    static AppController& instance();

    // Open or switch the SQLite DB (production uses %APPDATA%\MasterMultiTracks\mm.db;
    // e2e tests call openDatabase(tempPath) for isolated restart-persistence verification).
    void ensureDatabaseOpen();
    void openDatabase(const std::string& utf8DbPath);
    std::string databasePath() const { return dbPath_; }

    void addListener(Listener* l);
    void removeListener(Listener* l);
    void notifyListeners();

    // ---- Scanning / Albums / Refresh ----------------------------------------
    void analyzePaths(const std::vector<std::string>& utf8Paths);
    void resolveMixedFolderPrompt(scan::MixedFolderPolicy policy);
    void cancelMixedFolderPrompt();
    void refreshCurrentAlbum();
    void addTracksToCurrentAlbum(const std::vector<std::string>& utf8Paths);
    bool openAlbumById(std::int64_t albumId);
    bool relocateAlbumFolder(std::int64_t albumId, const std::string& newFolderPath);
    std::vector<RecentAlbumInfo> recentAlbums() const;

    // ---- Selection & Sorting ------------------------------------------------
    void selectTrack(std::int64_t trackId);
    std::int64_t selectedTrackId() const noexcept { return selectedTrackId_; }
    const albummodel::TrackView* selectedTrack() const;
    void setSort(albummodel::SortColumn col, bool ascending);
    albummodel::SortColumn sortColumn() const noexcept { return sortColumn_; }
    bool sortAscending() const noexcept { return sortAscending_; }

    // ---- Target, Exclusions, Alert Filters, Acknowledgements ----------------
    albummodel::TargetValidationResult setCustomTarget(const std::string& rawInput);
    void resetCustomTarget();
    void toggleFilterLoud();
    void toggleFilterQuiet();
    void toggleFilterClip();
    void clearAlertFilters();
    bool filterLoud() const noexcept { return filterLoud_; }
    bool filterQuiet() const noexcept { return filterQuiet_; }
    bool filterClip() const noexcept { return filterClip_; }
    void toggleTrackExcluded(std::int64_t trackId);
    void setAbExcludeOff(bool abOff);
    void toggleAbExcludeOff();
    void toggleAcknowledge(std::int64_t trackId, const std::string& alertKind, const std::string& column);

    // ---- Trim (REQ-WF-01) ---------------------------------------------------
    std::string setTrackTrimSeconds(std::int64_t trackId, double trimInSec, double trimOutSec);
    void toggleTrackTrimAb(std::int64_t trackId);
    void applyTrackTrimAcrossAlbum(std::int64_t sourceTrackId);
    void clearAllAlbumTrims();
    void toggleAlbumTrimShortcut(); // OQ-16: 1st press applies current track trim to all; 2nd press clears all

    // ---- Spot Markers (REQ-WF-02) -------------------------------------------
    std::int64_t addSpotMarker(std::int64_t trackId, std::int64_t tMs,
                               std::optional<double> freqHz, const std::string& note);
    void updateSpotNote(std::int64_t spotId, const std::string& note);
    void deleteSpot(std::int64_t spotId);
    std::int64_t handlePressSKey(std::optional<double> hoveredFreqHz = std::nullopt);
    std::vector<store::SpotRow> spotsForTrack(std::int64_t trackId) const;

    // ---- References (REQ-CC-02) ---------------------------------------------
    std::string addReferencePath(const std::string& utf8Path);
    void toggleReference(std::int64_t refId, bool enabled);
    void removeReference(std::int64_t refId);
    void setReferenceViewMode(albummodel::ReferenceViewMode mode);

    // ---- Suggestions (REQ-WF-06) --------------------------------------------
    std::vector<alertengine::MixSuggestion> suggestionsForTrack(std::int64_t trackId) const;
    void setSuggestionDismissed(std::int64_t trackId, const std::string& ruleKind,
                                const std::string& body, bool dismissed);

    // ---- Reports (REQ-WF-04) ------------------------------------------------
    bool exportSpotReportHtml(const std::string& destFilePath);
    std::string copySpotReportText();

    // ---- History Diff (REQ-WF-08) -------------------------------------------
    std::vector<albummodel::RunTrackDelta> computeRunDiff(std::int64_t runA, std::int64_t runB) const;

    // ---- Tagging, Artwork Staging, Album Builder & Release ZIP --------------
    release::TrackReleaseTags trackTags(std::int64_t trackId) const;
    void saveTrackTags(const release::TrackReleaseTags& tags);
    release::AlbumReleaseMeta albumReleaseMeta() const;
    void saveAlbumReleaseMeta(const release::AlbumReleaseMeta& meta);
    std::string uploadTrackArtwork(std::int64_t trackId, const std::string& sourceImagePath);
    std::string uploadAlbumArtwork(const std::string& sourceImagePath);
    void clearTrackArtwork(std::int64_t trackId);
    void clearAlbumArtwork();
    void applyAlbumMetaToAllTracks();

    void setTrackGenre(std::int64_t trackId, const std::string& genre);
    void setAlbumTracksGenre(const std::string& genre, bool onlyUnassigned = false);
    void setGenreCompareBasis(albummodel::GenreCompareBasis basis);
    albummodel::GenreCompareBasis genreCompareBasis() const noexcept { return genreCompareBasis_; }
    void setGenreFilter(const std::string& genre);
    void clearGenreFilter();
    const std::string& genreFilter() const noexcept { return genreFilter_; }

    std::int64_t createNewAlbum(const std::string& name);
    void removeTrackFromAlbum(std::int64_t trackId);
    void moveTrackOrder(std::int64_t trackId, int delta);
    release::ZipExportResult exportCurrentAlbumZip(const std::string& outputZipPath);

    // ---- Local Documents Storage, Cloud Sync & Album Backup/Restore ---------
    release::StorageConfig storageConfig() const;
    void setLocalStorageDirectory(const std::string& utf8Dir);
    void resetLocalStorageDirectory();
    void setCloudConfig(bool enabled, release::CloudProvider provider, const std::string& folder);
    std::string autoDetectCloudFolder(release::CloudProvider provider) const;
    std::string effectiveStorageRoot() const;
    release::AlbumCloudLocation currentAlbumCloudLocation() const;
    release::AlbumCloudLocation albumCloudLocation(std::int64_t albumId) const;
    release::EffectiveAlbumStorage effectiveAlbumStorage() const;
    release::EffectiveAlbumStorage effectiveAlbumStorage(std::int64_t albumId, const std::string& albumName) const;
    void setCurrentAlbumCloudLocation(const release::AlbumCloudLocation& loc);
    void resetCurrentAlbumCloudLocation();
    release::CloudSyncResult syncCurrentAlbumToCloud();
    release::CloudImportResult importSharedCloudAlbum(const std::string& sharedFolder);
    release::BackupResult backupCurrentAlbum(const std::string& optionalZipPath = {});
    release::RestoreResult restoreAlbumBackup(const std::string& archiveZipPath,
                                              const std::string& optionalDestDir = {});
    std::vector<release::BackupInfo> listAlbumBackups() const;

    // ---- Palettes, Views, Zoom (REQ-VZ-04/05/06) ----------------------------
    void setPalette(palette::PaletteId id);
    void setThemeMode(palette::ThemeMode mode);
    void toggleThemeMode();
    const palette::PaletteTokens& paletteTokens() const noexcept { return paletteTokens_; }

    void setColumnVisible(const std::string& colKey, bool visible);
    const VisibleColumns& visibleColumns() const noexcept { return visibleColumns_; }

    void setZoomPercent(int percent);
    void zoomIn();
    void zoomOut();
    void zoomReset();
    int zoomPercent() const noexcept { return zoomPercent_; }
    float zoomScale() const noexcept { return static_cast<float>(zoomPercent_) / 100.0f; }

    // ---- Player (REQ-WF-03) -------------------------------------------------
    bool playTrack(std::int64_t trackId);
    void togglePlayPause();
    void stopPlayback();
    void seekPlayback(double seconds);
    void setPlaybackVolume(float gain01);
    void playNextTrack();
    void playPrevTrack();
    player::AudioPlayer& player() noexcept { return player_; }
    const player::AudioPlayer& player() const noexcept { return player_; }

    // ---- State Accessors ----------------------------------------------------
    bool hasOpenAlbum() const noexcept { return snapshot_.albumId > 0; }
    const albummodel::AlbumSnapshot& snapshot() const noexcept { return snapshot_; }
    const std::vector<alertengine::TrackAlerts>& trackAlerts() const noexcept { return trackAlerts_; }
    const alertengine::TrackAlerts* alertsForTrack(std::int64_t trackId) const;
    const alertengine::AlertCounts& alertCounts() const noexcept { return alertCounts_; }
    const std::vector<alertengine::AcknowledgedEntry>& acknowledgedEntries() const noexcept { return ackedEntries_; }
    const store::ThresholdConfig& thresholds() const noexcept { return thresholds_; }

    bool hasPendingMixedPrompt() const noexcept { return pendingMixedAlbum_.has_value(); }
    const scan::ScannedAlbum* pendingMixedAlbum() const noexcept
    {
        return pendingMixedAlbum_.has_value() ? &(*pendingMixedAlbum_) : nullptr;
    }

    const std::vector<scan::ScanFailure>& lastFailedFiles() const noexcept { return lastFailedFiles_; }
    const std::vector<scan::ScanMember>& lastSkippedLossy() const noexcept { return lastSkippedLossy_; }
    const std::string& statusMessage() const noexcept { return statusMessage_; }
    const std::string& lastTargetError() const noexcept { return lastTargetError_; }
    const std::string& lastTrimError() const noexcept { return lastTrimError_; }
    std::string lastCopiedReportText() const { return lastCopiedReportText_; }

    // Filtered & sorted view indices into snapshot_.tracks
    std::vector<std::size_t> visibleTrackIndices() const;

    void setSpectrumHoveredFreqHz(std::optional<double> hz) noexcept { spectrumHoveredFreqHz_ = hz; }
    std::optional<double> spectrumHoveredFreqHz() const noexcept { return spectrumHoveredFreqHz_; }

private:
    AppController();
    ~AppController() = default;

    void loadPersistedUiPrefs();
    void saveVisibleColumns();
    void syncGenresAndLibraryStats();
    void recomputeAlertsAndNotify();
    void finishAnalyzingScannedAlbum(const scan::ScannedAlbum& album, const std::string& trigger);
    std::string defaultDbPath() const;

    std::unique_ptr<store::Store> store_;
    std::string dbPath_;
    store::ThresholdConfig thresholds_;
    scan::RefreshCoordinator refreshCoord_;
    player::AudioPlayer player_;

    albummodel::AlbumSnapshot snapshot_;
    std::vector<alertengine::TrackAlerts> trackAlerts_;
    alertengine::AlertCounts alertCounts_;
    std::vector<alertengine::AcknowledgedEntry> ackedEntries_;

    std::int64_t selectedTrackId_ = 0;
    albummodel::SortColumn sortColumn_ = albummodel::SortColumn::order;
    bool sortAscending_ = true;

    bool filterLoud_ = false;
    bool filterQuiet_ = false;
    bool filterClip_ = false;
    std::string genreFilter_;
    albummodel::GenreCompareBasis genreCompareBasis_ = albummodel::GenreCompareBasis::genreAverage;

    palette::PaletteId paletteId_ = palette::PaletteId::sunnyBeach;
    palette::ThemeMode themeMode_ = palette::ThemeMode::dark;
    palette::PaletteTokens paletteTokens_;
    VisibleColumns visibleColumns_;
    int zoomPercent_ = 100;

    std::optional<scan::ScannedAlbum> pendingMixedAlbum_;
    std::vector<scan::ScannedAlbum> pendingAlbumQueue_;
    std::vector<scan::ScanFailure> lastFailedFiles_;
    std::vector<scan::ScanMember> lastSkippedLossy_;
    std::vector<std::int64_t> lastMissingTrackIds_;
    std::string statusMessage_;
    std::string lastTargetError_;
    std::string lastTrimError_;
    std::string lastCopiedReportText_;

    std::optional<double> spectrumHoveredFreqHz_;
    std::int64_t lastSKeyEpochMs_ = 0;
    std::int64_t lastSKeySpotId_ = 0;
    std::int64_t lastSKeyTrackId_ = 0;
    bool albumTrimAppliedToggle_ = false;

    std::vector<Listener*> listeners_;
};

} // namespace mm::ui::shell
