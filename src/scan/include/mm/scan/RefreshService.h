// src/scan — MM-T10 incremental Refresh service (PLAN §5 card MM-T10; spec AM
// REQ-AM-07, EC-AM-07..10, AC-AM-024, AC-AM-025; EC-WF-03 trim-clamping on
// shortened files; AM §6 immutable accounting rows).
//
// Coordinates folder scan + SQLite cache probe + bounded worker-pool parallel
// measurement (mm::engine::analysis::analyzeTrack) + single-writer DB commits.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "mm/engine/MeasurementBundle.h"
#include "mm/scan/Scan.h"
#include "mm/store/Store.h"

namespace mm::scan
{

inline constexpr std::int64_t kEngineSchemaVersion = 1;

struct RefreshProgress
{
    int completed = 0;
    int total = 0;
    int measured = 0;
    int reused = 0;
    int failed = 0;
    std::string currentTrack;
};

struct RefreshOptions
{
    // 0 => auto: max(1, hardware_concurrency - 1)
    int workerThreads = 0;
    bool computeSpectrum = true;
    // 0 => system epoch ms (caller may inject deterministic timestamp in tests)
    std::int64_t nowMs = 0;
    // initial | refresh | trim | add_tracks | reference
    std::string trigger = "initial";
    // When > 0, operates on an existing album (refresh / add_tracks) instead of
    // looking up / creating by scanned.folderPath.
    std::int64_t existingAlbumId = 0;

    std::function<void(const RefreshProgress&)> onProgress;
    std::function<void(std::int64_t trackId)> onTrackReady;
    std::atomic<bool>* cancelFlag = nullptr;
};

struct RefreshResult
{
    std::int64_t albumId = 0;
    std::int64_t runId = 0;
    std::string status = "done"; // done | aborted
    int measured = 0;
    int reused = 0;
    int failed = 0;

    // EC-AM-07: existing DB tracks whose files were absent on disk.
    std::vector<std::int64_t> missingTrackIds;
    // EC-WF-03: tracks whose trim bounds had to be re-clamped after file shortened.
    std::vector<std::int64_t> trimAdjustedTrackIds;
    std::vector<ScanFailure> failedFiles;
};

// Fast deterministic 64-bit content hash (hex string) for cache-probe tie-break
// when file size matches but mtime changed (ADR-0003).
std::string hashFileContentHex(const std::string& utf8Path);

// Convert a FULL MeasurementBundle <-> SQLite SeriesRow for zero-decode trim
// re-gating, tinted waveform rendering, and Visual EQ spectrum display.
store::SeriesRow bundleToSeriesRow(std::int64_t measurementId,
                                   const engine::analysis::MeasurementBundle& bundle);

engine::analysis::MeasurementBundle seriesRowToBundle(const store::MeasurementRow& meas,
                                                      const store::SeriesRow& series);

// Analyze a scanned album or incrementally refresh an existing album:
//  - Reuses unchanged variants byte-identically via (size, mtime_ns) + hash tie-break.
//  - Measures new/changed variants in parallel on a bounded worker pool.
//  - Detects missing tracks (EC-AM-07) without deleting history.
//  - Re-clamps invalid trims on shortened files (EC-WF-03).
//  - Writes append-only run + measurement + series + accounting rows.
RefreshResult analyzeOrRefreshAlbum(store::Store& store,
                                    const ScannedAlbum& scanned,
                                    const RefreshOptions& options = {});

// Convenience: re-scan an existing album's folder on disk and run incremental refresh.
RefreshResult refreshAlbumFromDisk(store::Store& store,
                                   std::int64_t albumId,
                                   const RefreshOptions& options = {});

// Add tracks (files or folders) into an open album (REQ-WF-05 / EC-AM-03):
// probes new files, re-runs pairing for affected stems, measures new files only
// (existing tracks' measurements remain bit-identical).
RefreshResult addTracksToAlbum(store::Store& store,
                               std::int64_t albumId,
                               const std::vector<std::string>& utf8Paths,
                               const RefreshOptions& options = {});

// EC-AM-10: serializes concurrent refresh requests for the same album so an
// album never runs two analysis passes concurrently; a second request queues
// behind the active run and executes once the first finishes.
class RefreshCoordinator
{
public:
    RefreshResult runSerialized(store::Store& store,
                                std::int64_t albumId,
                                const std::function<RefreshResult()>& fn);

    bool isAlbumActive(std::int64_t albumId) const;

private:
    mutable std::mutex mapMutex_;
    std::map<std::int64_t, std::shared_ptr<std::mutex>> albumMutexes_;
    std::map<std::int64_t, int> activeCounts_;
};

} // namespace mm::scan
