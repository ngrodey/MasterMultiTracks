// src/ui/shell — AppController implementation.
#include "mm/ui/shell/AppController.h"

#include "mm/app/CommandRegistry.h"
#include "mm/app/RegisterFeature.h"
#include "mm/app/ShellModel.h"
#include "mm/ui/palette/StudioLookAndFeel.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace mm::ui::shell
{
namespace
{
namespace fs = std::filesystem;

std::int64_t nowEpochMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}
} // namespace

AppController& AppController::instance()
{
    static AppController ctrl;
    return ctrl;
}

AppController::AppController()
    : thresholds_(store::thresholdDefaults()),
      paletteTokens_(palette::resolvePalette(paletteId_, themeMode_))
{
}

std::string AppController::defaultDbPath() const
{
    const auto appData = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
                             .getChildFile("MasterMultiTracks");
    appData.createDirectory();
    return appData.getChildFile("mm.db").getFullPathName().toStdString();
}

void AppController::ensureDatabaseOpen()
{
    if (store_ != nullptr)
        return;
    openDatabase(defaultDbPath());
}

void AppController::openDatabase(const std::string& utf8DbPath)
{
    player_.stop();
    player_.unload();
    dbPath_ = utf8DbPath;
    store_ = std::make_unique<store::Store>(store::Store::open(utf8DbPath));
    snapshot_ = albummodel::AlbumSnapshot{};
    trackAlerts_.clear();
    ackedEntries_.clear();
    alertCounts_ = alertengine::AlertCounts{};
    selectedTrackId_ = 0;
    pendingMixedAlbum_.reset();
    pendingAlbumQueue_.clear();
    lastFailedFiles_.clear();
    lastSkippedLossy_.clear();
    lastMissingTrackIds_.clear();
    filterLoud_ = filterQuiet_ = filterClip_ = false;
    genreFilter_.clear();
    lastTargetError_.clear();
    lastTrimError_.clear();

    loadPersistedUiPrefs();

    // Auto-open most recent album if present
    const auto recents = store_->recentAlbums(10);
    if (!recents.empty())
        openAlbumById(recents.front());
    else
        notifyListeners();
}

void AppController::loadPersistedUiPrefs()
{
    if (!store_)
        return;

    if (const auto pk = store_->settingGet("ui.palette"))
        paletteId_ = palette::paletteIdFromKey(*pk);
    else
        paletteId_ = palette::PaletteId::sunnyBeach;

    if (const auto tm = store_->settingGet("ui.theme"))
        themeMode_ = (*tm == "light") ? palette::ThemeMode::light : palette::ThemeMode::dark;
    else
        themeMode_ = palette::ThemeMode::dark;

    paletteTokens_ = palette::resolvePalette(paletteId_, themeMode_);
    palette::installGlobalStudioLookAndFeel(paletteTokens_);

    if (const auto zm = store_->settingGet("ui.zoom_percent"))
    {
        try { zoomPercent_ = std::clamp(std::stoi(*zm), 50, 200); }
        catch (...) { zoomPercent_ = 100; }
    }
    else
    {
        zoomPercent_ = 100;
    }

    if (const auto gb = store_->settingGet("ui.genre_compare_basis"))
    {
        if (*gb == "album")
            genreCompareBasis_ = albummodel::GenreCompareBasis::albumGenreOnly;
        else if (*gb == "benchmark")
            genreCompareBasis_ = albummodel::GenreCompareBasis::industryBenchmark;
        else
            genreCompareBasis_ = albummodel::GenreCompareBasis::genreAverage;
    }
    else
    {
        genreCompareBasis_ = albummodel::GenreCompareBasis::genreAverage;
    }

    visibleColumns_ = VisibleColumns{};
    if (const auto vc = store_->settingGet("ui.visible_columns"))
    {
        std::istringstream iss(*vc);
        std::string item;
        while (std::getline(iss, item, ';'))
        {
            const auto eq = item.find('=');
            if (eq == std::string::npos) continue;
            const std::string k = item.substr(0, eq);
            const bool v = (item.substr(eq + 1) == "1");
            if (k == "lufs") visibleColumns_.lufs = v;
            else if (k == "gain") visibleColumns_.gain = v;
            else if (k == "genre") visibleColumns_.genre = v;
            else if (k == "genredelta") visibleColumns_.genreDelta = v;
            else if (k == "tp") visibleColumns_.truePeak = v;
            else if (k == "lra") visibleColumns_.lra = v;
            else if (k == "psr") visibleColumns_.psr = v;
            else if (k == "sub") visibleColumns_.sub = v;
            else if (k == "bass") visibleColumns_.bass = v;
            else if (k == "lowmid") visibleColumns_.lowMid = v;
            else if (k == "highmid") visibleColumns_.highMid = v;
            else if (k == "high") visibleColumns_.high = v;
        }
    }
}

void AppController::saveVisibleColumns()
{
    ensureDatabaseOpen();
    std::ostringstream oss;
    oss << "lufs=" << (visibleColumns_.lufs ? 1 : 0)
        << ";gain=" << (visibleColumns_.gain ? 1 : 0)
        << ";genre=" << (visibleColumns_.genre ? 1 : 0)
        << ";genredelta=" << (visibleColumns_.genreDelta ? 1 : 0)
        << ";tp=" << (visibleColumns_.truePeak ? 1 : 0)
        << ";lra=" << (visibleColumns_.lra ? 1 : 0)
        << ";psr=" << (visibleColumns_.psr ? 1 : 0)
        << ";sub=" << (visibleColumns_.sub ? 1 : 0)
        << ";bass=" << (visibleColumns_.bass ? 1 : 0)
        << ";lowmid=" << (visibleColumns_.lowMid ? 1 : 0)
        << ";highmid=" << (visibleColumns_.highMid ? 1 : 0)
        << ";high=" << (visibleColumns_.high ? 1 : 0);
    store_->settingSet("ui.visible_columns", oss.str());
}

void AppController::addListener(Listener* l)
{
    if (l != nullptr && std::find(listeners_.begin(), listeners_.end(), l) == listeners_.end())
        listeners_.push_back(l);
}

void AppController::removeListener(Listener* l)
{
    listeners_.erase(std::remove(listeners_.begin(), listeners_.end(), l), listeners_.end());
}

void AppController::notifyListeners()
{
    auto copy = listeners_;
    for (auto* l : copy)
        if (l != nullptr)
            l->onAppStateChanged();
}

void AppController::syncGenresAndLibraryStats()
{
    if (!store_)
        return;

    const auto albMeta = (snapshot_.albumId > 0)
                             ? release::loadAlbumReleaseMeta(*store_, snapshot_.albumId, snapshot_.name)
                             : release::AlbumReleaseMeta{};
    for (auto& tv : snapshot_.tracks)
    {
        auto tags = release::loadTrackTags(*store_, tv.trackId, tv.displayName);
        tv.genre = !tags.genre.empty() ? tags.genre : albMeta.genre;
    }

    struct LibAccum { double sum = 0.0; int count = 0; };
    std::unordered_map<std::string, LibAccum> libGroups;
    for (const auto& alb : store_->albums())
    {
        const auto curAlbMeta = release::loadAlbumReleaseMeta(*store_, alb.id, alb.name);
        for (const auto& tr : store_->tracksForAlbum(alb.id))
        {
            const auto tags = release::loadTrackTags(*store_, tr.id, tr.displayName);
            const std::string g = !tags.genre.empty() ? tags.genre : curAlbMeta.genre;
            const std::string key = albummodel::normalizeGenreKey(g);
            if (key.empty())
                continue;
            const auto hist = store_->measurementHistory(tr.id);
            if (hist.empty() || hist.front().status != "ok")
                continue;
            auto& acc = libGroups[key];
            acc.sum += hist.front().integratedLufs;
            ++acc.count;
        }
    }

    snapshot_.libraryGenreStats.clear();
    for (const auto& [key, acc] : libGroups)
    {
        if (acc.count > 0)
        {
            snapshot_.libraryGenreStats[key] = albummodel::LibraryGenreStat{
                acc.sum / static_cast<double>(acc.count),
                acc.count
            };
        }
    }
    snapshot_.genreCompareBasis = genreCompareBasis_;
    snapshot_.recompute();
}

void AppController::recomputeAlertsAndNotify()
{
    syncGenresAndLibraryStats();
    ackedEntries_.clear();
    trackAlerts_ = alertengine::evaluateAlbumAlerts(snapshot_, thresholds_, &alertCounts_, &ackedEntries_);
    if (selectedTrack() == nullptr && !snapshot_.tracks.empty())
        selectedTrackId_ = snapshot_.tracks.front().trackId;
    notifyListeners();
}

void AppController::analyzePaths(const std::vector<std::string>& utf8Paths)
{
    if (utf8Paths.empty())
        return;
    ensureDatabaseOpen();
    lastTargetError_.clear();
    lastTrimError_.clear();

    std::vector<scan::ScannedAlbum> discovered;
    std::vector<scan::ScanMember> looseFiles;
    std::vector<scan::ScanFailure> looseFailures;
    std::string looseFolder;
    decoder::AudioFormatManager mgr;

    for (const auto& p : utf8Paths)
    {
        std::error_code ec;
        const std::u8string u8(reinterpret_cast<const char8_t*>(p.data()), p.size());
        const fs::path fp(u8);
        if (fs::is_directory(fp, ec))
        {
            scan::ScanOptions sopts;
            sopts.recursive = true;
            sopts.policy = scan::MixedFolderPolicy::ask;
            const auto sr = scan::scanFolder(p, sopts);
            for (const auto& a : sr.albums)
                discovered.push_back(a);
        }
        else if (decoder::AudioFormatManager::isSupportedExtension(p))
        {
            if (looseFolder.empty())
            {
                const auto parentU8 = fp.parent_path().u8string();
                looseFolder = std::string(reinterpret_cast<const char*>(parentU8.data()), parentU8.size());
            }
            scan::ScanMember m;
            scan::ScanFailure f;
            if (scan::probeFile(mgr, p, m, &f))
                looseFiles.push_back(std::move(m));
            else
                looseFailures.push_back(std::move(f));
        }
    }

    if (!looseFiles.empty())
    {
        scan::ScannedAlbum sa;
        sa.folderPath = looseFolder;
        const std::u8string u8f(reinterpret_cast<const char8_t*>(looseFolder.data()), looseFolder.size());
        const auto leaf = fs::path(u8f).filename().u8string();
        sa.albumName = std::string(reinterpret_cast<const char*>(leaf.data()), leaf.size());
        if (sa.albumName.empty()) sa.albumName = "Dropped Files";
        sa.tracks = scan::pairMembers(looseFiles);
        sa.failedFiles = looseFailures;
        sa.prompt = scan::evaluateMixedFolder(sa.tracks);
        sa.promptDecided = !sa.prompt.required;
        discovered.push_back(std::move(sa));
    }

    if (discovered.empty())
    {
        statusMessage_ = "No supported audio files found.";
        notifyListeners();
        return;
    }

    // Queue all discovered albums (AC-AM-003 recursive discography)
    pendingAlbumQueue_.clear();
    for (std::size_t i = 0; i < discovered.size(); ++i)
    {
        auto& alb = discovered[i];
        // Check persisted mixed policy for this folder (OQ-05)
        const std::string pkey = "mixed_policy_" + scan::folderPolicyKey(alb.folderPath);
        if (const auto saved = store_->settingGet(pkey))
        {
            if (*saved == scan::kMixedFolderOptionAnalyzeAll)
                scan::applyMixedPolicy(alb, scan::MixedFolderPolicy::analyzeAll);
            else if (*saved == scan::kMixedFolderOptionLosslessOnly)
                scan::applyMixedPolicy(alb, scan::MixedFolderPolicy::losslessOnly);
        }

        if (!alb.promptDecided && alb.prompt.required)
        {
            pendingMixedAlbum_ = alb;
            for (std::size_t j = i + 1; j < discovered.size(); ++j)
                pendingAlbumQueue_.push_back(discovered[j]);
            statusMessage_ = "Mixed lossy/lossless folder detected — choose policy.";
            notifyListeners();
            return;
        }
        finishAnalyzingScannedAlbum(alb, "initial");
    }
}

void AppController::resolveMixedFolderPrompt(scan::MixedFolderPolicy policy)
{
    if (!pendingMixedAlbum_.has_value())
        return;
    ensureDatabaseOpen();

    auto alb = *pendingMixedAlbum_;
    pendingMixedAlbum_.reset();

    scan::applyMixedPolicy(alb, policy);
    const std::string pkey = "mixed_policy_" + scan::folderPolicyKey(alb.folderPath);
    if (policy == scan::MixedFolderPolicy::analyzeAll)
        store_->settingSet(pkey, scan::kMixedFolderOptionAnalyzeAll);
    else if (policy == scan::MixedFolderPolicy::losslessOnly)
        store_->settingSet(pkey, scan::kMixedFolderOptionLosslessOnly);

    finishAnalyzingScannedAlbum(alb, "initial");

    // Process remaining queued discography albums
    auto queue = std::move(pendingAlbumQueue_);
    pendingAlbumQueue_.clear();
    for (auto& next : queue)
    {
        if (!next.promptDecided && next.prompt.required)
        {
            pendingMixedAlbum_ = next;
            notifyListeners();
            return;
        }
        finishAnalyzingScannedAlbum(next, "initial");
    }
}

void AppController::cancelMixedFolderPrompt()
{
    pendingMixedAlbum_.reset();
    pendingAlbumQueue_.clear();
    statusMessage_ = "Mixed-folder scan canceled.";
    notifyListeners();
}

void AppController::finishAnalyzingScannedAlbum(const scan::ScannedAlbum& album, const std::string& trigger)
{
    ensureDatabaseOpen();
    lastSkippedLossy_ = album.skippedUnpairedLossy;

    scan::RefreshOptions ropts;
    ropts.trigger = trigger;
    const auto res = scan::analyzeOrRefreshAlbum(*store_, album, ropts);

    lastFailedFiles_ = res.failedFiles;
    lastMissingTrackIds_ = res.missingTrackIds;
    snapshot_ = albummodel::loadAlbumSnapshot(*store_, res.albumId, lastMissingTrackIds_);
    snapshot_.hasMixedFormats = album.hasMixedFormats || snapshot_.hasMixedFormats;
    snapshot_.sortTracks(sortColumn_, sortAscending_);
    selectedTrackId_ = snapshot_.tracks.empty() ? 0 : snapshot_.tracks.front().trackId;

    statusMessage_ = "Analyzed " + snapshot_.name + ": " + std::to_string(res.measured)
                     + " measured, " + std::to_string(res.reused) + " reused"
                     + (res.failed > 0 ? (", " + std::to_string(res.failed) + " failed") : "") + ".";
    recomputeAlertsAndNotify();
}

void AppController::refreshCurrentAlbum()
{
    if (!hasOpenAlbum())
        return;
    ensureDatabaseOpen();

    const std::int64_t aid = snapshot_.albumId;
    const auto res = refreshCoord_.runSerialized(*store_, aid, [&]()
    {
        scan::RefreshOptions ropts;
        ropts.trigger = "refresh";
        return scan::refreshAlbumFromDisk(*store_, aid, ropts);
    });

    lastFailedFiles_ = res.failedFiles;
    lastMissingTrackIds_ = res.missingTrackIds;
    snapshot_ = albummodel::loadAlbumSnapshot(*store_, aid, lastMissingTrackIds_);
    for (const auto tid : res.trimAdjustedTrackIds)
        for (auto& t : snapshot_.tracks)
            if (t.trackId == tid)
                t.trimAdjusted = true;
    snapshot_.sortTracks(sortColumn_, sortAscending_);

    statusMessage_ = "Refreshed " + snapshot_.name + ": " + std::to_string(res.measured)
                     + " measured, " + std::to_string(res.reused) + " reused.";
    recomputeAlertsAndNotify();
}

void AppController::addTracksToCurrentAlbum(const std::vector<std::string>& utf8Paths)
{
    if (!hasOpenAlbum() || utf8Paths.empty())
        return;
    ensureDatabaseOpen();

    scan::RefreshOptions ropts;
    ropts.trigger = "add_tracks";
    const auto res = scan::addTracksToAlbum(*store_, snapshot_.albumId, utf8Paths, ropts);
    lastFailedFiles_ = res.failedFiles;
    snapshot_ = albummodel::loadAlbumSnapshot(*store_, snapshot_.albumId, lastMissingTrackIds_);
    snapshot_.sortTracks(sortColumn_, sortAscending_);
    statusMessage_ = "Added tracks: " + std::to_string(res.measured) + " measured, "
                     + std::to_string(res.reused) + " reused.";
    recomputeAlertsAndNotify();
}

bool AppController::openAlbumById(std::int64_t albumId)
{
    ensureDatabaseOpen();
    if (!store_->album(albumId).has_value())
        return false;
    store_->pushRecentAlbum(albumId, 10);
    genreFilter_.clear();
    lastMissingTrackIds_.clear();
    lastFailedFiles_.clear();
    lastSkippedLossy_.clear();
    snapshot_ = albummodel::loadAlbumSnapshot(*store_, albumId);
    snapshot_.sortTracks(sortColumn_, sortAscending_);
    selectedTrackId_ = snapshot_.tracks.empty() ? 0 : snapshot_.tracks.front().trackId;
    statusMessage_ = "Opened " + snapshot_.name + " (" + std::to_string(snapshot_.tracks.size()) + " tracks).";
    recomputeAlertsAndNotify();
    return true;
}

bool AppController::relocateAlbumFolder(std::int64_t albumId, const std::string& newFolderPath)
{
    ensureDatabaseOpen();
    const auto alb = store_->album(albumId);
    if (!alb.has_value())
        return false;
    const auto res = store_->relocateAlbumRoot(albumId, alb->folderPath, newFolderPath);
    if (!res.applied)
    {
        statusMessage_ = "Relocate failed (path collision).";
        notifyListeners();
        return false;
    }
    openAlbumById(albumId);
    statusMessage_ = "Relocated album folder (" + std::to_string(res.variantsRewritten) + " files updated).";
    notifyListeners();
    return true;
}

std::vector<RecentAlbumInfo> AppController::recentAlbums() const
{
    std::vector<RecentAlbumInfo> out;
    if (!store_)
        return out;
    for (const auto id : store_->recentAlbums(10))
    {
        if (const auto alb = store_->album(id))
        {
            RecentAlbumInfo info;
            info.albumId = alb->id;
            info.name = alb->name;
            info.folderPath = alb->folderPath;
            std::error_code ec;
            const std::u8string u8(reinterpret_cast<const char8_t*>(alb->folderPath.data()),
                                   alb->folderPath.size());
            info.pathMissing = !fs::exists(fs::path(u8), ec);
            out.push_back(std::move(info));
        }
    }
    return out;
}

void AppController::selectTrack(std::int64_t trackId)
{
    if (selectedTrackId_ == trackId)
        return;
    selectedTrackId_ = trackId;
    lastTrimError_.clear();
    notifyListeners();
}

const albummodel::TrackView* AppController::selectedTrack() const
{
    for (const auto& t : snapshot_.tracks)
        if (t.trackId == selectedTrackId_)
            return &t;
    return nullptr;
}

void AppController::setSort(albummodel::SortColumn col, bool ascending)
{
    sortColumn_ = col;
    sortAscending_ = ascending;
    snapshot_.sortTracks(sortColumn_, sortAscending_);
    recomputeAlertsAndNotify();
}

albummodel::TargetValidationResult AppController::setCustomTarget(const std::string& rawInput)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return { false, 0.0, "No album open" };
    const auto res = albummodel::setAlbumCustomTarget(*store_, snapshot_, rawInput);
    lastTargetError_ = res.ok ? "" : res.errorMessage;
    recomputeAlertsAndNotify();
    return res;
}

void AppController::resetCustomTarget()
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return;
    lastTargetError_.clear();
    albummodel::resetAlbumCustomTarget(*store_, snapshot_);
    recomputeAlertsAndNotify();
}

void AppController::toggleFilterLoud()  { filterLoud_ = !filterLoud_; notifyListeners(); }
void AppController::toggleFilterQuiet() { filterQuiet_ = !filterQuiet_; notifyListeners(); }
void AppController::toggleFilterClip()  { filterClip_ = !filterClip_; notifyListeners(); }
void AppController::clearAlertFilters() { filterLoud_ = filterQuiet_ = filterClip_ = false; notifyListeners(); }

void AppController::toggleTrackExcluded(std::int64_t trackId)
{
    ensureDatabaseOpen();
    for (const auto& t : snapshot_.tracks)
    {
        if (t.trackId == trackId)
        {
            albummodel::setTrackExcluded(*store_, snapshot_, trackId, !t.excluded);
            recomputeAlertsAndNotify();
            return;
        }
    }
}

void AppController::setAbExcludeOff(bool abOff)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return;
    albummodel::setAlbumAbExcludeOff(*store_, snapshot_, abOff);
    recomputeAlertsAndNotify();
}

void AppController::toggleAbExcludeOff()
{
    setAbExcludeOff(!snapshot_.abExcludeOff);
}

void AppController::toggleAcknowledge(std::int64_t trackId,
                                      const std::string& alertKind,
                                      const std::string& column)
{
    ensureDatabaseOpen();
    alertengine::toggleAcknowledgement(*store_, snapshot_, trackId, alertKind, column);
    recomputeAlertsAndNotify();
}

std::string AppController::setTrackTrimSeconds(std::int64_t trackId, double trimInSec, double trimOutSec)
{
    ensureDatabaseOpen();
    const std::string err = albummodel::setTrackTrimSeconds(*store_, snapshot_, trackId, trimInSec, trimOutSec);
    lastTrimError_ = err;
    recomputeAlertsAndNotify();
    return err;
}

void AppController::toggleTrackTrimAb(std::int64_t trackId)
{
    for (auto& t : snapshot_.tracks)
    {
        if (t.trackId == trackId)
        {
            t.trimAbShowingFull = !t.trimAbShowingFull;
            snapshot_.recompute();
            recomputeAlertsAndNotify();
            return;
        }
    }
}

void AppController::applyTrackTrimAcrossAlbum(std::int64_t sourceTrackId)
{
    ensureDatabaseOpen();
    double inSec = 0.0, outSec = 0.0;
    for (const auto& t : snapshot_.tracks)
    {
        if (t.trackId == sourceTrackId)
        {
            inSec = static_cast<double>(t.trimInMs.value_or(0)) / 1000.0;
            outSec = static_cast<double>(t.trimOutMs.value_or(0)) / 1000.0;
            break;
        }
    }
    albummodel::applyTrimAcrossAlbum(*store_, snapshot_, inSec, outSec);
    albumTrimAppliedToggle_ = (inSec > 0.0 || outSec > 0.0);
    statusMessage_ = "Applied trim offsets across all tracks in album.";
    recomputeAlertsAndNotify();
}

void AppController::clearAllAlbumTrims()
{
    ensureDatabaseOpen();
    albummodel::clearTrimAcrossAlbum(*store_, snapshot_);
    albumTrimAppliedToggle_ = false;
    statusMessage_ = "Cleared all trims in album.";
    recomputeAlertsAndNotify();
}

void AppController::toggleAlbumTrimShortcut()
{
    if (albumTrimAppliedToggle_)
        clearAllAlbumTrims();
    else if (selectedTrackId_ > 0)
        applyTrackTrimAcrossAlbum(selectedTrackId_);
}

std::int64_t AppController::addSpotMarker(std::int64_t trackId, std::int64_t tMs,
                                          std::optional<double> freqHz, const std::string& note)
{
    ensureDatabaseOpen();
    store::SpotRow sp;
    sp.trackId = trackId;
    sp.tMs = std::max<std::int64_t>(0, tMs);
    sp.freqHz = freqHz;
    sp.note = note.size() > 2000 ? note.substr(0, 2000) : note; // 2000 char cap (REQ-WF-02)
    sp.createdAtMs = nowEpochMs();
    const auto id = store_->insertSpot(sp);
    notifyListeners();
    return id;
}

void AppController::updateSpotNote(std::int64_t spotId, const std::string& note)
{
    ensureDatabaseOpen();
    const std::string capped = note.size() > 2000 ? note.substr(0, 2000) : note;
    // Update via delete+reinsert preserving timestamp & freq if needed, or direct SQL:
    for (const auto& t : snapshot_.tracks)
    {
        for (auto sp : store_->spotsForTrack(t.trackId))
        {
            if (sp.id == spotId)
            {
                store_->deleteSpot(spotId);
                sp.id = 0;
                sp.note = capped;
                store_->insertSpot(sp);
                notifyListeners();
                return;
            }
        }
    }
}

void AppController::deleteSpot(std::int64_t spotId)
{
    ensureDatabaseOpen();
    store_->deleteSpot(spotId);
    notifyListeners();
}

std::int64_t AppController::handlePressSKey(std::optional<double> hoveredFreqHz)
{
    ensureDatabaseOpen();
    std::int64_t tid = player_.isLoaded() ? player_.currentTrackId() : selectedTrackId_;
    if (tid <= 0 && !snapshot_.tracks.empty())
        tid = snapshot_.tracks.front().trackId;
    if (tid <= 0)
        return 0;

    const std::int64_t tMs = (player_.isLoaded() && player_.currentTrackId() == tid)
                                 ? static_cast<std::int64_t>(std::llround(player_.positionSeconds() * 1000.0))
                                 : 0; // EC-WF-05: stopped -> 0 s
    const std::optional<double> freq = hoveredFreqHz.has_value() ? hoveredFreqHz : spectrumHoveredFreqHz_;
    const std::int64_t now = nowEpochMs();

    // EC-WF-05: second press within 250 ms on same track updates instead of duplicating
    if (lastSKeySpotId_ > 0 && lastSKeyTrackId_ == tid && (now - lastSKeyEpochMs_) <= 250)
    {
        store_->deleteSpot(lastSKeySpotId_);
    }

    const auto id = addSpotMarker(tid, tMs, freq, "");
    lastSKeyEpochMs_ = now;
    lastSKeySpotId_ = id;
    lastSKeyTrackId_ = tid;
    statusMessage_ = freq.has_value()
                         ? ("Marked frequency spot at " + std::to_string(static_cast<int>(std::llround(*freq))) + " Hz")
                         : "Marked timestamp spot.";
    notifyListeners();
    return id;
}

std::vector<store::SpotRow> AppController::spotsForTrack(std::int64_t trackId) const
{
    if (!store_ || trackId <= 0)
        return {};
    return store_->spotsForTrack(trackId);
}

std::string AppController::addReferencePath(const std::string& utf8Path)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return "Open an album before loading references";
    const std::string err = albummodel::addReferenceFromPath(*store_, snapshot_, utf8Path);
    statusMessage_ = err.empty() ? "Loaded reference track/album." : ("Reference error: " + err);
    notifyListeners();
    return err;
}

void AppController::toggleReference(std::int64_t refId, bool enabled)
{
    ensureDatabaseOpen();
    albummodel::toggleReferenceEnabled(*store_, snapshot_, refId, enabled);
    notifyListeners();
}

void AppController::removeReference(std::int64_t refId)
{
    ensureDatabaseOpen();
    albummodel::removeReference(*store_, snapshot_, refId);
    notifyListeners();
}

void AppController::setReferenceViewMode(albummodel::ReferenceViewMode mode)
{
    snapshot_.referenceViewMode = mode;
    notifyListeners();
}

std::vector<alertengine::MixSuggestion> AppController::suggestionsForTrack(std::int64_t trackId) const
{
    if (!store_)
        return {};
    for (std::size_t i = 0; i < snapshot_.tracks.size(); ++i)
    {
        if (snapshot_.tracks[i].trackId == trackId && i < trackAlerts_.size())
        {
            return alertengine::generateTrackSuggestions(
                snapshot_.tracks[i], snapshot_.stats, trackAlerts_[i], thresholds_,
                store_->suggestionsForTrack(trackId));
        }
    }
    return {};
}

void AppController::setSuggestionDismissed(std::int64_t trackId, const std::string& ruleKind,
                                           const std::string& body, bool dismissed)
{
    ensureDatabaseOpen();
    const std::int64_t runId = snapshot_.runs.empty() ? 0 : snapshot_.runs.front().id;
    if (runId <= 0)
        return;
    alertengine::setSuggestionDismissedState(*store_, trackId, runId, ruleKind, body, dismissed);
    notifyListeners();
}

bool AppController::exportSpotReportHtml(const std::string& destFilePath)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return false;
    const auto data = report::collectSpotReportData(*store_, snapshot_, thresholds_);
    const std::string html = report::renderInteractiveHtml(data);
    const std::u8string u8(reinterpret_cast<const char8_t*>(destFilePath.data()), destFilePath.size());
    std::ofstream out(fs::path(u8), std::ios::binary | std::ios::trunc);
    if (!out)
        return false;
    out.write(html.data(), static_cast<std::streamsize>(html.size()));
    statusMessage_ = "Exported interactive HTML Spot Report.";
    notifyListeners();
    return true;
}

std::string AppController::copySpotReportText()
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return {};
    const auto data = report::collectSpotReportData(*store_, snapshot_, thresholds_);
    lastCopiedReportText_ = report::renderPlainText(data);
    juce::SystemClipboard::copyTextToClipboard(juce::String::fromUTF8(lastCopiedReportText_.c_str()));
    statusMessage_ = "Copied Spot Report text to clipboard.";
    notifyListeners();
    return lastCopiedReportText_;
}

std::vector<albummodel::RunTrackDelta> AppController::computeRunDiff(std::int64_t runA, std::int64_t runB) const
{
    if (!store_ || !hasOpenAlbum())
        return {};
    return albummodel::computeRunDiff(*store_, snapshot_.albumId, runA, runB);
}

void AppController::setPalette(palette::PaletteId id)
{
    ensureDatabaseOpen();
    paletteId_ = id;
    paletteTokens_ = palette::resolvePalette(paletteId_, themeMode_);
    palette::installGlobalStudioLookAndFeel(paletteTokens_);
    store_->settingSet("ui.palette", palette::paletteKey(paletteId_));
    notifyListeners();
}

void AppController::setThemeMode(palette::ThemeMode mode)
{
    ensureDatabaseOpen();
    themeMode_ = mode;
    paletteTokens_ = palette::resolvePalette(paletteId_, themeMode_);
    palette::installGlobalStudioLookAndFeel(paletteTokens_);
    store_->settingSet("ui.theme", mode == palette::ThemeMode::light ? "light" : "dark");
    notifyListeners();
}

void AppController::toggleThemeMode()
{
    setThemeMode(themeMode_ == palette::ThemeMode::dark ? palette::ThemeMode::light
                                                        : palette::ThemeMode::dark);
}

void AppController::setColumnVisible(const std::string& colKey, bool visible)
{
    if (colKey == "lufs") visibleColumns_.lufs = visible;
    else if (colKey == "gain") visibleColumns_.gain = visible;
    else if (colKey == "genre") visibleColumns_.genre = visible;
    else if (colKey == "genredelta") visibleColumns_.genreDelta = visible;
    else if (colKey == "tp") visibleColumns_.truePeak = visible;
    else if (colKey == "lra") visibleColumns_.lra = visible;
    else if (colKey == "psr") visibleColumns_.psr = visible;
    else if (colKey == "sub") visibleColumns_.sub = visible;
    else if (colKey == "bass") visibleColumns_.bass = visible;
    else if (colKey == "lowmid") visibleColumns_.lowMid = visible;
    else if (colKey == "highmid") visibleColumns_.highMid = visible;
    else if (colKey == "high") visibleColumns_.high = visible;
    saveVisibleColumns();
    notifyListeners();
}

void AppController::setZoomPercent(int percent)
{
    ensureDatabaseOpen();
    zoomPercent_ = std::clamp((percent / 10) * 10, 50, 200);
    store_->settingSet("ui.zoom_percent", std::to_string(zoomPercent_));
    notifyListeners();
}

void AppController::zoomIn()    { setZoomPercent(zoomPercent_ + 10); }
void AppController::zoomOut()   { setZoomPercent(zoomPercent_ - 10); }
void AppController::zoomReset() { setZoomPercent(100); }

bool AppController::playTrack(std::int64_t trackId)
{
    for (const auto& t : snapshot_.tracks)
    {
        if (t.trackId == trackId && !t.missing && !t.primaryPath.empty())
        {
            selectedTrackId_ = trackId;
            const bool ok = player_.loadTrack(trackId, t.primaryPath);
            if (ok)
                player_.play();
            notifyListeners();
            return ok;
        }
    }
    return false;
}

void AppController::togglePlayPause()
{
    if (!player_.isPlaying() && selectedTrackId_ > 0
        && (!player_.isLoaded() || player_.currentTrackId() != selectedTrackId_))
    {
        playTrack(selectedTrackId_);
        return;
    }
    player_.togglePlayPause();
    notifyListeners();
}

void AppController::stopPlayback()
{
    player_.stop();
    notifyListeners();
}

void AppController::seekPlayback(double seconds)
{
    if ((!player_.isLoaded() || (selectedTrackId_ > 0 && player_.currentTrackId() != selectedTrackId_))
        && selectedTrackId_ > 0)
    {
        for (const auto& t : snapshot_.tracks)
        {
            if (t.trackId == selectedTrackId_ && !t.missing && !t.primaryPath.empty())
            {
                const bool wasPlaying = player_.isPlaying();
                if (player_.loadTrack(t.trackId, t.primaryPath) && wasPlaying)
                    player_.play();
                break;
            }
        }
    }
    player_.seekSeconds(seconds);
    notifyListeners();
}

void AppController::setPlaybackVolume(float gain01)
{
    player_.setVolume(gain01);
    notifyListeners();
}

void AppController::playNextTrack()
{
    const auto indices = visibleTrackIndices();
    for (std::size_t i = 0; i < indices.size(); ++i)
    {
        if (snapshot_.tracks[indices[i]].trackId == selectedTrackId_ && i + 1 < indices.size())
        {
            playTrack(snapshot_.tracks[indices[i + 1]].trackId);
            return;
        }
    }
}

void AppController::playPrevTrack()
{
    const auto indices = visibleTrackIndices();
    for (std::size_t i = 1; i < indices.size(); ++i)
    {
        if (snapshot_.tracks[indices[i]].trackId == selectedTrackId_)
        {
            playTrack(snapshot_.tracks[indices[i - 1]].trackId);
            return;
        }
    }
}

const alertengine::TrackAlerts* AppController::alertsForTrack(std::int64_t trackId) const
{
    for (const auto& a : trackAlerts_)
        if (a.trackId == trackId)
            return &a;
    return nullptr;
}

std::vector<std::size_t> AppController::visibleTrackIndices() const
{
    const std::string normFilter = albummodel::normalizeGenreKey(genreFilter_);
    std::vector<std::size_t> out;
    out.reserve(snapshot_.tracks.size());
    for (std::size_t i = 0; i < snapshot_.tracks.size(); ++i)
    {
        if (i < trackAlerts_.size()
            && !alertengine::matchesAlertFilter(trackAlerts_[i], filterLoud_, filterQuiet_, filterClip_))
            continue;
        if (!normFilter.empty()
            && albummodel::normalizeGenreKey(snapshot_.tracks[i].genre) != normFilter)
            continue;
        out.push_back(i);
    }

    // Honor custom album trackOrder when using default track-order sort
    if (sortColumn_ == albummodel::SortColumn::order && store_ && snapshot_.albumId > 0)
    {
        const auto meta = release::loadAlbumReleaseMeta(*store_, snapshot_.albumId, snapshot_.name);
        if (!meta.trackOrder.empty())
        {
            std::unordered_map<std::int64_t, std::size_t> rank;
            for (std::size_t r = 0; r < meta.trackOrder.size(); ++r)
                rank[meta.trackOrder[r]] = r;
            const auto posOf = [&](std::size_t idx) -> std::size_t
            {
                const auto it = rank.find(snapshot_.tracks[idx].trackId);
                return it != rank.end() ? it->second : (meta.trackOrder.size() + idx);
            };
            std::stable_sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b)
            {
                return sortAscending_ ? (posOf(a) < posOf(b)) : (posOf(a) > posOf(b));
            });
        }
    }
    return out;
}

// ============================================================================
// Tagging, Artwork Staging, Album Builder & Release ZIP
// ============================================================================
release::TrackReleaseTags AppController::trackTags(std::int64_t trackId) const
{
    if (!store_ || trackId <= 0)
        return {};
    std::string defTitle;
    for (const auto& t : snapshot_.tracks)
        if (t.trackId == trackId)
        {
            defTitle = t.displayName;
            break;
        }
    return release::loadTrackTags(*store_, trackId, defTitle);
}

void AppController::saveTrackTags(const release::TrackReleaseTags& tags)
{
    ensureDatabaseOpen();
    if (tags.trackId <= 0)
        return;
    release::saveTrackTags(*store_, tags);

    // Sync display name in DB if user edited track title
    if (!tags.title.empty())
    {
        if (auto tr = store_->track(tags.trackId))
        {
            if (tr->displayName != tags.title)
            {
                tr->displayName = tags.title;
                store_->updateTrack(*tr);
                snapshot_ = albummodel::loadAlbumSnapshot(*store_, snapshot_.albumId, lastMissingTrackIds_);
                snapshot_.sortTracks(sortColumn_, sortAscending_);
            }
        }
    }
    statusMessage_ = "Saved release tags for \"" + tags.title + "\".";
    recomputeAlertsAndNotify();
}

release::AlbumReleaseMeta AppController::albumReleaseMeta() const
{
    if (!store_ || !hasOpenAlbum())
        return {};
    return release::loadAlbumReleaseMeta(*store_, snapshot_.albumId, snapshot_.name);
}

void AppController::saveAlbumReleaseMeta(const release::AlbumReleaseMeta& meta)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return;
    auto copy = meta;
    copy.albumId = snapshot_.albumId;
    release::saveAlbumReleaseMeta(*store_, copy);

    if (!copy.title.empty())
    {
        if (auto alb = store_->album(snapshot_.albumId))
        {
            if (alb->name != copy.title)
            {
                alb->name = copy.title;
                store_->updateAlbum(*alb);
                snapshot_.name = copy.title;
            }
        }
    }
    statusMessage_ = "Saved album release metadata.";
    notifyListeners();
}

std::string AppController::uploadTrackArtwork(std::int64_t trackId, const std::string& sourceImagePath)
{
    ensureDatabaseOpen();
    if (trackId <= 0)
        return {};
    std::string err;
    const std::string root = hasOpenAlbum() ? effectiveAlbumStorage().storageRoot : effectiveStorageRoot();
    const std::string staged = release::stageArtworkImage(
        sourceImagePath, root, "track", trackId, &err);
    if (staged.empty())
    {
        statusMessage_ = "Artwork upload failed: " + err;
        notifyListeners();
        return {};
    }
    auto tags = trackTags(trackId);
    tags.trackId = trackId;
    tags.artworkPath = staged;
    release::saveTrackTags(*store_, tags);
    statusMessage_ = "Uploaded cover artwork for track.";
    notifyListeners();
    return staged;
}

std::string AppController::uploadAlbumArtwork(const std::string& sourceImagePath)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return {};
    std::string err;
    const std::string staged = release::stageArtworkImage(
        sourceImagePath, effectiveAlbumStorage().storageRoot, "album", snapshot_.albumId, &err);
    if (staged.empty())
    {
        statusMessage_ = "Album cover upload failed: " + err;
        notifyListeners();
        return {};
    }
    auto meta = albumReleaseMeta();
    meta.albumId = snapshot_.albumId;
    meta.coverArtPath = staged;
    release::saveAlbumReleaseMeta(*store_, meta);
    statusMessage_ = "Uploaded album cover artwork.";
    notifyListeners();
    return staged;
}

void AppController::clearTrackArtwork(std::int64_t trackId)
{
    ensureDatabaseOpen();
    if (trackId <= 0)
        return;
    auto tags = trackTags(trackId);
    tags.trackId = trackId;
    tags.artworkPath.clear();
    release::saveTrackTags(*store_, tags);
    statusMessage_ = "Cleared track artwork.";
    notifyListeners();
}

void AppController::clearAlbumArtwork()
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return;
    auto meta = albumReleaseMeta();
    meta.albumId = snapshot_.albumId;
    meta.coverArtPath.clear();
    release::saveAlbumReleaseMeta(*store_, meta);
    statusMessage_ = "Cleared album cover artwork.";
    notifyListeners();
}

void AppController::applyAlbumMetaToAllTracks()
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return;
    const auto meta = albumReleaseMeta();
    const auto vis = visibleTrackIndices();
    int seq = 0;
    for (std::size_t idx : vis)
    {
        ++seq;
        const auto& tr = snapshot_.tracks[idx];
        auto tags = release::loadTrackTags(*store_, tr.trackId, tr.displayName);
        if (!meta.title.empty()) tags.album = meta.title;
        if (!meta.artist.empty())
        {
            if (tags.artist.empty()) tags.artist = meta.artist;
            tags.albumArtist = meta.artist;
        }
        if (!meta.year.empty()) tags.year = meta.year;
        if (!meta.genre.empty()) tags.genre = meta.genre;
        if (tags.trackNumber <= 0) tags.trackNumber = seq;
        if (tags.artworkPath.empty() && !meta.coverArtPath.empty())
            tags.artworkPath = meta.coverArtPath;
        release::saveTrackTags(*store_, tags);
    }
    statusMessage_ = "Applied album tags & cover to all tracks.";
    recomputeAlertsAndNotify();
}

void AppController::setTrackGenre(std::int64_t trackId, const std::string& genre)
{
    ensureDatabaseOpen();
    if (trackId <= 0)
        return;
    auto tags = trackTags(trackId);
    tags.trackId = trackId;
    tags.genre = genre;
    release::saveTrackTags(*store_, tags);
    statusMessage_ = genre.empty() ? "Cleared genre assignment."
                                   : ("Assigned genre \"" + genre + "\" to track.");
    recomputeAlertsAndNotify();
}

void AppController::setAlbumTracksGenre(const std::string& genre, bool onlyUnassigned)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return;
    int updated = 0;
    for (const auto& tv : snapshot_.tracks)
    {
        auto tags = trackTags(tv.trackId);
        if (onlyUnassigned && !tags.genre.empty())
            continue;
        tags.trackId = tv.trackId;
        tags.genre = genre;
        release::saveTrackTags(*store_, tags);
        ++updated;
    }
    if (!onlyUnassigned && !genre.empty())
    {
        auto meta = albumReleaseMeta();
        meta.genre = genre;
        release::saveAlbumReleaseMeta(*store_, meta);
    }
    statusMessage_ = genre.empty()
                         ? ("Cleared genre on " + std::to_string(updated) + " track(s).")
                         : ("Assigned genre \"" + genre + "\" to " + std::to_string(updated) + " track(s).");
    recomputeAlertsAndNotify();
}

void AppController::setGenreCompareBasis(albummodel::GenreCompareBasis basis)
{
    ensureDatabaseOpen();
    genreCompareBasis_ = basis;
    const char* key = "auto";
    if (basis == albummodel::GenreCompareBasis::albumGenreOnly)
        key = "album";
    else if (basis == albummodel::GenreCompareBasis::industryBenchmark)
        key = "benchmark";
    store_->settingSet("ui.genre_compare_basis", key);
    recomputeAlertsAndNotify();
}

void AppController::setGenreFilter(const std::string& genre)
{
    const std::string nextNorm = albummodel::normalizeGenreKey(genre);
    if (nextNorm.empty() || albummodel::normalizeGenreKey(genreFilter_) == nextNorm)
        genreFilter_.clear();
    else
        genreFilter_ = genre;
    notifyListeners();
}

void AppController::clearGenreFilter()
{
    if (genreFilter_.empty())
        return;
    genreFilter_.clear();
    notifyListeners();
}

std::int64_t AppController::createNewAlbum(const std::string& name)
{
    ensureDatabaseOpen();
    player_.stop();
    player_.unload();

    const std::string finalName = name.empty() ? ("Custom Album " + std::to_string(store_->albums().size() + 1))
                                               : name;
    const fs::path builderRoot = fs::path(std::u8string(reinterpret_cast<const char8_t*>(effectiveStorageRoot().data()),
                                                        effectiveStorageRoot().size()))
                                 / "Albums"
                                 / fs::path(release::sanitizeFilename(finalName, "Album") + "_" + std::to_string(nowEpochMs()));
    std::error_code ec;
    fs::create_directories(builderRoot, ec);

    store::AlbumRow alb;
    alb.name = finalName;
    const auto u8 = builderRoot.u8string();
    alb.folderPath = std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
    alb.addedAtMs = nowEpochMs();
    const std::int64_t newId = store_->insertAlbum(alb);
    store_->pushRecentAlbum(newId, 10);

    release::AlbumReleaseMeta meta;
    meta.albumId = newId;
    meta.title = finalName;
    release::saveAlbumReleaseMeta(*store_, meta);

    openAlbumById(newId);
    statusMessage_ = "Created album \"" + finalName + "\". Drop tracks or click + Tracks to build it.";
    notifyListeners();
    return newId;
}

void AppController::removeTrackFromAlbum(std::int64_t trackId)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum() || trackId <= 0)
        return;
    if (player_.isLoaded() && player_.currentTrackId() == trackId)
    {
        player_.stop();
        player_.unload();
    }
    store_->deleteTrack(trackId);
    auto meta = albumReleaseMeta();
    meta.trackOrder.erase(std::remove(meta.trackOrder.begin(), meta.trackOrder.end(), trackId),
                          meta.trackOrder.end());
    release::saveAlbumReleaseMeta(*store_, meta);

    snapshot_ = albummodel::loadAlbumSnapshot(*store_, snapshot_.albumId, lastMissingTrackIds_);
    snapshot_.sortTracks(sortColumn_, sortAscending_);
    if (selectedTrackId_ == trackId)
        selectedTrackId_ = snapshot_.tracks.empty() ? 0 : snapshot_.tracks.front().trackId;
    statusMessage_ = "Removed track from album.";
    recomputeAlertsAndNotify();
}

void AppController::moveTrackOrder(std::int64_t trackId, int delta)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum() || trackId <= 0 || delta == 0)
        return;

    sortColumn_ = albummodel::SortColumn::order;
    sortAscending_ = true;

    auto meta = albumReleaseMeta();
    // Initialize trackOrder with current track list if empty or missing entries
    std::vector<std::int64_t> order;
    for (std::int64_t id : meta.trackOrder)
    {
        for (const auto& tr : snapshot_.tracks)
        {
            if (tr.trackId == id && std::find(order.begin(), order.end(), id) == order.end())
            {
                order.push_back(id);
                break;
            }
        }
    }
    for (const auto& tr : snapshot_.tracks)
    {
        if (std::find(order.begin(), order.end(), tr.trackId) == order.end())
            order.push_back(tr.trackId);
    }

    const auto it = std::find(order.begin(), order.end(), trackId);
    if (it == order.end())
        return;
    const int idx = static_cast<int>(it - order.begin());
    const int nextIdx = std::clamp(idx + delta, 0, static_cast<int>(order.size()) - 1);
    if (idx != nextIdx)
        std::swap(order[static_cast<std::size_t>(idx)], order[static_cast<std::size_t>(nextIdx)]);

    meta.trackOrder = order;
    release::saveAlbumReleaseMeta(*store_, meta);

    // Update track numbers cleanly to match new sequence
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        auto tags = trackTags(order[i]);
        tags.trackId = order[i];
        tags.trackNumber = static_cast<int>(i + 1);
        tags.customOrder = static_cast<int>(i);
        release::saveTrackTags(*store_, tags);
    }

    statusMessage_ = "Reordered track in album.";
    notifyListeners();
}

release::ZipExportResult AppController::exportCurrentAlbumZip(const std::string& outputZipPath)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return { false, outputZipPath, 0, "Open an album first." };
    const auto res = release::exportAlbumReleaseZip(*store_, snapshot_, thresholds_, outputZipPath);
    if (res.ok)
        statusMessage_ = "Exported release ZIP (" + std::to_string(res.tracksExported) + " tracks).";
    else
        statusMessage_ = "ZIP export failed: " + res.error;
    notifyListeners();
    return res;
}

// ============================================================================
// Local Documents Storage, Cloud Sync & Album Backup/Restore
// ============================================================================
release::StorageConfig AppController::storageConfig() const
{
    if (!store_)
    {
        release::StorageConfig def;
        def.localStorageDir = release::defaultDocumentsStorageDir();
        return def;
    }
    return release::loadStorageConfig(*store_);
}

void AppController::setLocalStorageDirectory(const std::string& utf8Dir)
{
    ensureDatabaseOpen();
    auto cfg = release::loadStorageConfig(*store_);
    cfg.localStorageDir = utf8Dir.empty() ? release::defaultDocumentsStorageDir() : utf8Dir;
    release::saveStorageConfig(*store_, cfg);
    statusMessage_ = "Local storage set to: " + cfg.localStorageDir;
    notifyListeners();
}

void AppController::resetLocalStorageDirectory()
{
    setLocalStorageDirectory(release::defaultDocumentsStorageDir());
}

void AppController::setCloudConfig(bool enabled, release::CloudProvider provider, const std::string& folder)
{
    ensureDatabaseOpen();
    auto cfg = release::loadStorageConfig(*store_);
    cfg.cloudEnabled = enabled;
    cfg.provider = provider;
    cfg.cloudFolder = folder;
    release::saveStorageConfig(*store_, cfg);
    statusMessage_ = enabled
                         ? ("Cloud storage configured: " + release::cloudProviderDisplayName(provider))
                         : "Switched to local Documents storage.";
    notifyListeners();
}

std::string AppController::autoDetectCloudFolder(release::CloudProvider provider) const
{
    return release::detectCloudProviderFolder(provider);
}

std::string AppController::effectiveStorageRoot() const
{
    return release::effectiveStorageRoot(storageConfig());
}

release::AlbumCloudLocation AppController::currentAlbumCloudLocation() const
{
    return albumCloudLocation(snapshot_.albumId);
}

release::AlbumCloudLocation AppController::albumCloudLocation(std::int64_t albumId) const
{
    if (!store_ || albumId <= 0)
        return {};
    return release::loadAlbumCloudLocation(*store_, albumId);
}

release::EffectiveAlbumStorage AppController::effectiveAlbumStorage() const
{
    return effectiveAlbumStorage(snapshot_.albumId, snapshot_.name);
}

release::EffectiveAlbumStorage AppController::effectiveAlbumStorage(std::int64_t albumId,
                                                                    const std::string& albumName) const
{
    const auto globalCfg = storageConfig();
    const auto albLoc = albumCloudLocation(albumId);
    return release::resolveAlbumStorage(globalCfg, albLoc, albumId, albumName);
}

void AppController::setCurrentAlbumCloudLocation(const release::AlbumCloudLocation& loc)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return;
    auto copy = loc;
    copy.albumId = snapshot_.albumId;
    release::saveAlbumCloudLocation(*store_, copy);
    const auto eff = effectiveAlbumStorage();
    statusMessage_ = eff.isCustom
                         ? ("Album location set: " + eff.targetFolder)
                         : "Album using global default storage location.";
    notifyListeners();
}

void AppController::resetCurrentAlbumCloudLocation()
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return;
    release::clearAlbumCloudLocation(*store_, snapshot_.albumId);
    statusMessage_ = "Album reverted to global default storage location.";
    notifyListeners();
}

release::CloudSyncResult AppController::syncCurrentAlbumToCloud()
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return { false, {}, 0, 0, "Open an album before syncing." };
    const auto cfg = release::loadStorageConfig(*store_);
    const auto albLoc = release::loadAlbumCloudLocation(*store_, snapshot_.albumId);
    const auto eff = release::resolveAlbumStorage(cfg, albLoc, snapshot_.albumId, snapshot_.name);
    const auto res = release::syncAlbumToCloud(*store_, snapshot_, cfg, albLoc);
    if (res.ok)
        statusMessage_ = "Synced album & DB to " + release::cloudProviderDisplayName(eff.provider)
                         + " -> " + res.syncedFolder
                         + " (" + std::to_string(res.tracksCopied) + " copied, "
                         + std::to_string(res.tracksSkipped) + " unchanged).";
    else
        statusMessage_ = "Cloud sync failed: " + res.error;
    notifyListeners();
    return res;
}

release::CloudImportResult AppController::importSharedCloudAlbum(const std::string& sharedFolder)
{
    ensureDatabaseOpen();
    const auto res = release::importSharedCloudAlbum(*store_, sharedFolder);
    if (res.ok)
    {
        openAlbumById(res.albumId);
        statusMessage_ = "Imported shared album \"" + res.albumName + "\" from cloud folder.";
        notifyListeners();
    }
    else
    {
        statusMessage_ = "Cloud import failed: " + res.error;
        notifyListeners();
    }
    return res;
}

release::BackupResult AppController::backupCurrentAlbum(const std::string& optionalZipPath)
{
    ensureDatabaseOpen();
    if (!hasOpenAlbum())
        return { false, {}, 0, "Open an album before backing up." };
    const auto effRoot = effectiveAlbumStorage().storageRoot;
    const std::string target = optionalZipPath.empty()
                                   ? (effRoot.empty() ? effectiveStorageRoot() : effRoot)
                                   : optionalZipPath;
    const auto res = release::backupAlbumToArchive(*store_, snapshot_, target);
    if (res.ok)
        statusMessage_ = "Backed up album & " + std::to_string(res.trackFilesBackedUp) + " track files.";
    else
        statusMessage_ = "Backup failed: " + res.error;
    notifyListeners();
    return res;
}

release::RestoreResult AppController::restoreAlbumBackup(const std::string& archiveZipPath,
                                                         const std::string& optionalDestDir)
{
    ensureDatabaseOpen();
    const std::string dest = optionalDestDir.empty() ? effectiveStorageRoot() : optionalDestDir;
    const auto res = release::restoreAlbumFromArchive(*store_, archiveZipPath, dest);
    if (res.ok)
    {
        openAlbumById(res.albumId);
        statusMessage_ = "Restored album backup (" + std::to_string(res.trackFilesRestored) + " tracks).";
        notifyListeners();
    }
    else
    {
        statusMessage_ = "Restore failed: " + res.error;
        notifyListeners();
    }
    return res;
}

std::vector<release::BackupInfo> AppController::listAlbumBackups() const
{
    auto out = release::listAlbumBackups(effectiveStorageRoot());
    if (hasOpenAlbum())
    {
        const auto effRoot = effectiveAlbumStorage().storageRoot;
        if (!effRoot.empty() && effRoot != effectiveStorageRoot())
        {
            for (auto& b : release::listAlbumBackups(effRoot))
            {
                const bool seen = std::any_of(out.begin(), out.end(), [&](const auto& ex)
                {
                    return ex.archivePath == b.archivePath;
                });
                if (!seen)
                    out.push_back(std::move(b));
            }
        }
    }
    return out;
}

namespace
{
void registerCoreCommands()
{
    app::setGlobalFileDropHandler([](const std::vector<std::string>& paths)
    {
        AppController::instance().analyzePaths(paths);
    });
    auto& reg = app::CommandRegistry::instance();
    reg.registerCommand({ "app-open-default-db", "Open Default App Database", "app",
                          [] { AppController::instance().ensureDatabaseOpen(); } });
    reg.registerCommand({ "am-refresh", "Refresh Analysis", "analysis",
                          [] { AppController::instance().refreshCurrentAlbum(); } });
    reg.registerCommand({ "cc-toggle-ab-exclude", "Toggle Exclusion A/B", "compare",
                          [] { AppController::instance().toggleAbExcludeOff(); } });
    reg.registerCommand({ "cc-reset-target", "Reset Custom LUFS Target", "compare",
                          [] { AppController::instance().resetCustomTarget(); } });
    reg.registerCommand({ "cc-filter-loud", "Toggle Loud Alert Filter", "compare",
                          [] { AppController::instance().toggleFilterLoud(); } });
    reg.registerCommand({ "cc-filter-quiet", "Toggle Quiet Alert Filter", "compare",
                          [] { AppController::instance().toggleFilterQuiet(); } });
    reg.registerCommand({ "cc-filter-clip", "Toggle Clip Alert Filter", "compare",
                          [] { AppController::instance().toggleFilterClip(); } });
    reg.registerCommand({ "wf-copy-report", "Copy Spot Report to Clipboard", "workflow",
                          [] { AppController::instance().copySpotReportText(); } });
    reg.registerCommand({ "wf-mark-spot", "Mark Spot (S)", "workflow",
                          [] { AppController::instance().handlePressSKey(); } });
    reg.registerCommand({ "wf-trim-album-toggle", "Toggle Album-Wide Trim", "workflow",
                          [] { AppController::instance().toggleAlbumTrimShortcut(); } });
    reg.registerCommand({ "wf-play-toggle", "Play / Pause", "workflow",
                          [] { AppController::instance().togglePlayPause(); } });
    reg.registerCommand({ "wf-new-album", "Create New Album", "workflow",
                          [] { AppController::instance().createNewAlbum({}); } });
    reg.registerCommand({ "wf-cloud-sync", "Sync Album to Cloud Storage", "workflow",
                          [] { AppController::instance().syncCurrentAlbumToCloud(); } });
    reg.registerCommand({ "wf-backup-album", "Backup Current Album", "workflow",
                          [] { AppController::instance().backupCurrentAlbum(); } });
    reg.registerCommand({ "vz-zoom-in", "Zoom In", "viz",
                          [] { AppController::instance().zoomIn(); } });
    reg.registerCommand({ "vz-zoom-out", "Zoom Out", "viz",
                          [] { AppController::instance().zoomOut(); } });
    reg.registerCommand({ "vz-zoom-reset", "Zoom Reset 100%", "viz",
                          [] { AppController::instance().zoomReset(); } });
    reg.registerCommand({ "vz-theme-toggle", "Toggle Dark / Light Theme", "viz",
                          [] { AppController::instance().toggleThemeMode(); } });
}

MM_REGISTER_FEATURE(registerCoreCommands)
} // namespace

} // namespace mm::ui::shell
