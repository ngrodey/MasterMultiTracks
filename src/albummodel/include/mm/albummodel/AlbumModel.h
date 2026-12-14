// src/albummodel — MM-T12 stats/target engine + MM-T19a reference service +
// MM-T30 run history diff (PLAN §5; specs CC REQ-CC-01..05, AM REQ-AM-06,
// WF REQ-WF-01/05/07/08).
//
// Single resolved pipeline (EC-WF-04): target -> included set -> active trim.
// Purity (AC-WF-014): never references any external gating concepts.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "mm/engine/MeasurementBundle.h"
#include "mm/scan/RefreshService.h"
#include "mm/store/Store.h"

namespace mm::albummodel
{

enum class SortColumn
{
    order = 0,
    name,
    duration,
    integrated,
    truePeak,
    lra,
    psr,
    gainOffset,
    bandSub,
    bandBass,
    bandLowMid,
    bandHighMid,
    bandHigh,
    genre,
    genreDelta,
};

enum class ReferenceViewMode
{
    spectrum = 0,
    loudness = 1,
    both = 2,
};

enum class GenreCompareBasis
{
    genreAverage = 0,       // Album peer mean (>=2 peers) -> Library peer mean -> Genre benchmark
    albumGenreOnly = 1,     // Mean of included tracks with this genre in the open album
    industryBenchmark = 2,  // Curated genre loudness reference LUFS
};

struct GenreBenchmark
{
    const char* name = "";
    double referenceLufs = -14.0;
    const char* typicalRange = "";
};

struct GenreAverageSummary
{
    std::string genre;
    int trackCount = 0;
    int includedCount = 0;
    double albumMeanLufs = -99.9;
    double minLufs = -99.9;
    double maxLufs = -99.9;
    double spreadLu = 0.0;
    bool hasLibraryAvg = false;
    int libraryTrackCount = 0;
    double libraryMeanLufs = -99.9;
    bool hasReferenceLufs = false;
    double referenceLufs = -14.0;
};

struct LibraryGenreStat
{
    double meanLufs = -99.9;
    int trackCount = 0;
};

const std::vector<GenreBenchmark>& stockGenreBenchmarks();
std::string normalizeGenreKey(const std::string& rawGenre);
std::optional<GenreBenchmark> lookupGenreBenchmark(const std::string& rawGenre);

struct TrackMetrics
{
    bool valid = false;
    double integratedLufs = -99.9;
    double lraLu = 0.0;
    double truePeakDbtp = -99.9;
    double samplePeakDbfs = -99.9;
    double psrDb = 0.0;
    double maxShortTermLufs = -99.9;
    std::array<double, 5> bandsDb = { -200.0, -200.0, -200.0, -200.0, -200.0 };
    double durationSeconds = 0.0;
    int sampleRate = 48000;
    int channels = 2;
};

struct TrackView
{
    std::int64_t trackId = 0;
    std::string stem;
    std::string displayName;
    std::string primaryPath;
    std::string primaryFormat;
    std::string secondaryPath;
    std::string secondaryFormat;

    bool hasPair = false;
    bool hasLossyMember = false;
    bool hasLosslessMember = false;
    bool possibleMismatchedPair = false;
    bool excluded = false;
    bool missing = false;
    bool trimAdjusted = false;

    std::optional<std::int64_t> trimInMs;
    std::optional<std::int64_t> trimOutMs;
    bool trimAbShowingFull = false; // false = A (trimmed active), true = B (full active)

    TrackMetrics full;
    TrackMetrics trimmed;
    TrackMetrics active; // resolved per trimInMs/trimOutMs and trimAbShowingFull

    // Secondary pair member stats (AC-AM-009)
    bool hasSecondaryMetrics = false;
    TrackMetrics secondary;

    // Stored display/trim series (loaded lazily or on snapshot load)
    std::optional<store::SeriesRow> series;

    // Derived relative to album Target / album band means
    double gainOffsetLu = 0.0;
    std::array<double, 5> bandDeltasDb = { 0.0, 0.0, 0.0, 0.0, 0.0 };

    // Assigned track genre & comparison against genre average LUFS
    std::string genre;
    bool hasGenreComparison = false;
    double genreAvgLufs = -99.9;
    double genreDeltaLu = 0.0;
    bool hasGenreRef = false;
    double genreRefLufs = -99.9;
    double genreRefDeltaLu = 0.0;
    int genrePeerCount = 0;
    bool genreAvgFromBenchmark = false;

    bool hasTrim() const noexcept
    {
        return (trimInMs.has_value() && *trimInMs > 0)
               || (trimOutMs.has_value() && *trimOutMs > 0);
    }

    bool isTrimActive() const noexcept
    {
        return hasTrim() && !trimAbShowingFull && trimmed.valid;
    }
};

struct AlbumStats
{
    bool valid = false; // false when 0 included tracks (EC-CC-07)
    int totalTracks = 0;
    int includedTracks = 0;
    int excludedTracks = 0;
    int missingTracks = 0;

    double meanIntegratedLufs = -99.9;
    double minIntegratedLufs = -99.9;
    double maxIntegratedLufs = -99.9;
    double spreadLu = 0.0; // max - min (OQ-09 / AC-AM-021)
    double meanLraLu = 0.0;
    double meanPsrDb = 0.0;
    std::array<double, 5> bandMeansDb = { -200.0, -200.0, -200.0, -200.0, -200.0 };

    bool hasCustomTarget = false;
    double customTargetLufs = -14.0;
    double targetLufs = -99.9; // customTargetLufs if set else meanIntegratedLufs
};

struct TargetValidationResult
{
    bool ok = false;
    double parsedValue = 0.0;
    std::string errorMessage;
};

// OQ-13 / AC-CC-009: validates [-40.0, 0.0] LUFS string input.
TargetValidationResult validateCustomTargetInput(const std::string& rawText);

struct ReferenceEntry
{
    std::int64_t id = 0;
    std::string name;
    std::string sourcePath;
    bool enabled = true;
    bool missing = false;

    double integratedLufs = -99.9;
    double lraLu = 0.0;
    double psrDb = 0.0;
    double truePeakDbtp = -99.9;
    std::array<double, 5> bandsDb = { -200.0, -200.0, -200.0, -200.0, -200.0 };
    std::vector<std::uint16_t> spectrum256;

    // Deltas: main album Target/mean minus reference (AC-CC-004)
    double deltaLufs = 0.0;
    double deltaPsrDb = 0.0;
    double deltaBassDb = 0.0;
    double deltaSubDb = 0.0;
};

struct RunTrackDelta
{
    std::int64_t trackId = 0;
    std::string displayName;
    bool hasBefore = false;
    bool hasAfter = false;
    double beforeLufs = -99.9;
    double afterLufs = -99.9;
    double deltaLufs = 0.0;
    double deltaTpDb = 0.0;
    double deltaLraLu = 0.0;
};

struct AlbumSnapshot
{
    std::int64_t albumId = 0;
    std::string name;
    std::string folderPath;
    bool abExcludeOff = false; // A = false (exclusions ON), B = true (exclusions OFF)
    bool hasMixedFormats = false;

    AlbumStats stats;
    std::vector<TrackView> tracks;
    std::vector<ReferenceEntry> references;
    ReferenceViewMode referenceViewMode = ReferenceViewMode::both;
    GenreCompareBasis genreCompareBasis = GenreCompareBasis::genreAverage;
    std::unordered_map<std::string, LibraryGenreStat> libraryGenreStats;
    std::vector<GenreAverageSummary> genreSummaries;
    std::vector<store::RunRow> runs;
    std::vector<store::AckRow> acks;

    // Pure pipeline recompute (EC-WF-04): resolves active trim -> included set
    // -> album mean/spread/band means -> Target -> per-track gain & band deltas
    // -> reference deltas. Never mutates references into album stats (AC-CC-003).
    void recompute();

    // Sort tracks deterministically in place (AC-VZ-004).
    void sortTracks(SortColumn column, bool ascending);
};

// Load a complete AlbumSnapshot from SQLite (including series for waveform/trim/spectrum).
AlbumSnapshot loadAlbumSnapshot(store::Store& store,
                                std::int64_t albumId,
                                const std::vector<std::int64_t>& missingTrackIds = {});

// Recompute a single track's trimmed metrics zero-decode from its stored SeriesRow (OQ-15/33/34).
// Returns empty string on success, or an error message (e.g. EC-WF-01 < 3 s).
std::string recomputeTrackTrimFromSeries(TrackView& tv);

// Persist per-track exclusion + recompute snapshot.
void setTrackExcluded(store::Store& store, AlbumSnapshot& snap, std::int64_t trackId, bool excluded);

// Flip exclusion A/B switch + persist + recompute (AC-CC-015/016).
void setAlbumAbExcludeOff(store::Store& store, AlbumSnapshot& snap, bool abOff);

// Set or reset custom target + persist + recompute (AC-CC-007/008/009).
TargetValidationResult setAlbumCustomTarget(store::Store& store, AlbumSnapshot& snap, const std::string& input);
void resetAlbumCustomTarget(store::Store& store, AlbumSnapshot& snap);

// Set per-track trim (seconds from start, seconds from end) + persist + recompute.
// Returns empty string on success or validation message (EC-WF-01).
std::string setTrackTrimSeconds(store::Store& store, AlbumSnapshot& snap,
                                std::int64_t trackId, double trimInSec, double trimOutSec);

// OQ-16 / AC-WF-003: apply offsets (seconds) to every track in the album, or clear all trims.
void applyTrimAcrossAlbum(store::Store& store, AlbumSnapshot& snap, double trimInSec, double trimOutSec);
void clearTrimAcrossAlbum(store::Store& store, AlbumSnapshot& snap);

// MM-T19a: Reference tracks/albums side-list (persisted in album settings JSON / settings table;
// never enters album tracks/stats/accounting — AC-CC-003).
// Returns empty string on success, or error message (EC-CC-01).
std::string addReferenceFromPath(store::Store& store, AlbumSnapshot& snap, const std::string& utf8Path);
void toggleReferenceEnabled(store::Store& store, AlbumSnapshot& snap, std::int64_t refId, bool enabled);
void removeReference(store::Store& store, AlbumSnapshot& snap, std::int64_t refId);

// MM-T30: Two-run diff (AC-AM-022 / AC-WF-013).
std::vector<RunTrackDelta> computeRunDiff(store::Store& store,
                                          std::int64_t albumId,
                                          std::int64_t runA,
                                          std::int64_t runB);

} // namespace mm::albummodel
