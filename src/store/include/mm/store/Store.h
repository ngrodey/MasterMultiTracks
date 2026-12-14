// mm::store::Store — SQLite persistence façade (MM-T08).
//
// Design (docs/architecture/02-analysis/storage-schema.md + ADR-0003):
//  - Single DB file; WAL journal + foreign_keys ON applied per connection;
//    single-writer discipline: every mutation runs under the Store's write
//    mutex (reads are lock-free; SQLITE uses FULLMUTEX + busy_timeout).
//  - Schema migrations via PRAGMA user_version (see Schema.h); migrateTo()
//    supports up AND down (down is test/support; product only steps up).
//  - measurements / accounting_rows are append-only (DB triggers enforce it).
//  - Incremental-refresh cache probe: (size, mtime_ns) fast path against the
//    latest ok measurement; equal-size/same-stem ambiguity escalates to the
//    xxh64 content_hash column (hashing itself lives in the scan lane).
//  - relocateAlbumRoot(): folder-move DAO (albums.folder_path + variants.path
//    prefix rewrite) — ready for MM-T18.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

struct sqlite3;

namespace mm::store
{
    struct StoreError : std::runtime_error
    {
        int sqliteCode = 0;
        StoreError(std::string msg, int code = 0)
            : std::runtime_error(std::move(msg)), sqliteCode(code) {}
    };

    // ------------------------------------------------------------------ rows
    struct AlbumRow
    {
        std::int64_t id = 0;
        std::string name;
        std::string folderPath;
        std::int64_t addedAtMs = 0;
        bool hasCustomTarget = false;
        double customTargetLufs = 0.0;
        bool abExcludeOff = false;
        std::string settingsJson = "{}";
    };

    struct TrackRow
    {
        std::int64_t id = 0;
        std::int64_t albumId = 0;
        std::string stem; // case-folded pairing key (OQ-03)
        std::string displayName;
        std::int64_t addedAtMs = 0;
        bool excluded = false;
        std::optional<std::int64_t> trimInMs;
        std::optional<std::int64_t> trimOutMs;
    };

    struct VariantRow
    {
        std::int64_t id = 0;
        std::int64_t trackId = 0;
        std::string path;
        std::string format; // wav|aiff|flac|mp3
        std::string codecClass; // lossless|lossy
        std::int64_t size = 0;
        std::int64_t mtimeNs = 0;
        std::optional<std::string> contentHash; // xxh64 hex; set on tie-break/refresh
        std::optional<std::int64_t> durationMs;
        std::optional<std::int64_t> sampleRate;
        std::optional<std::int64_t> channels;
    };

    struct RunRow
    {
        std::int64_t id = 0;
        std::int64_t albumId = 0;
        std::int64_t startedAtMs = 0;
        std::optional<std::int64_t> finishedAtMs;
        std::string trigger; // initial|refresh|trim|add_tracks|reference
        std::string status; // open|done|aborted
        int measured = 0;
        int reused = 0;
        int failed = 0;
    };

    struct MeasurementRow
    {
        std::int64_t id = 0;
        std::int64_t trackId = 0;
        std::int64_t variantId = 0;
        std::int64_t runId = 0;
        std::optional<std::int64_t> trimInMs;
        std::optional<std::int64_t> trimOutMs;
        double integratedLufs = 0.0;
        std::optional<double> lraLu;
        double truePeakDbtp = 0.0;
        std::optional<double> samplePeakDbfs;
        std::optional<double> psrDb;
        std::optional<double> stMaxLufs;
        std::optional<double> bandSub, bandBass, bandLowmid, bandHighmid, bandHigh;
        std::string status = "ok"; // ok|failed
        std::optional<std::string> failReason;
        std::int64_t engineVer = 0;
        std::int64_t runStartedAtMs = 0; // joined from runs for convenience
    };

    struct SeriesRow
    {
        std::int64_t measurementId = 0;
        int gridMs = 100;
        int sampleRate = 0;
        std::vector<float> momentaryDb;
        std::vector<float> shortTermDb;
        std::vector<float> msLinear;
        std::vector<std::int16_t> wavePeak; // interleaved (min,max); empty = absent
        std::vector<std::int16_t> waveRms; // empty = absent
        std::vector<std::vector<float>> bandFrames; // 5 x n; empty = absent
        std::vector<std::uint16_t> spectrumFrames; // cols x 256; empty = absent
    };

    struct SpotRow
    {
        std::int64_t id = 0;
        std::int64_t trackId = 0;
        std::int64_t tMs = 0;
        std::optional<double> freqHz;
        std::string note;
        std::optional<std::string> colorTag;
        std::int64_t createdAtMs = 0;
    };

    struct AckRow
    {
        std::int64_t id = 0;
        std::int64_t trackId = 0;
        std::string alertKind; // loud|quiet|clip
        std::string column; // gain|bass|sub|lowmid|highmid|high|lra|psr
        std::int64_t createdAtMs = 0;
    };

    struct SuggestionRow
    {
        std::int64_t id = 0;
        std::int64_t trackId = 0;
        std::int64_t runId = 0;
        std::string kind;
        std::string body;
        bool dismissed = false;
    };

    struct AccountingRow
    {
        std::int64_t id = 0;
        std::int64_t runId = 0;
        std::int64_t albumId = 0;
        std::string trackKey;
        std::string outcome; // measured|reused|failed
        std::int64_t recordedAtMs = 0;
    };

    // Per-track outcome handed to finishRun(); one immutable accounting row
    // each (AM §6). References never count, failed runs never count — that
    // gating logic belongs to the future licensing module; the store just
    // records truth.
    struct RunOutcome
    {
        std::string trackKey;
        std::string outcome; // measured|reused|failed
    };

    struct CacheProbe
    {
        enum class Verdict
        {
            Miss, // no prior ok measurement for this file identity
            Hit, // (size, mtime_ns) fast-path match — reuse measurementId
            NeedsHash, // size equal, mtime differs (or copy-in ambiguity):
                       // caller must xxh64 and compare via variantsForStem/
                       // setContentHash, then treat hash match as a reuse
        };
        Verdict verdict = Verdict::Miss;
        std::int64_t variantId = 0; // existing variant row for this path (0 = none)
        std::int64_t measurementId = 0; // reusable row on Hit (latest ok, untrimmed)
    };

    // AC-AM-022 substrate: per-track deltas between any two runs.
    struct RunDiffRow
    {
        std::int64_t trackId = 0;
        std::string stem;
        std::optional<MeasurementRow> before; // latest ok measurement in runA
        std::optional<MeasurementRow> after; // latest ok measurement in runB
    };

    struct RelocateResult
    {
        bool applied = false;
        int variantsRewritten = 0;
        std::vector<std::string> collisions; // new paths already present -> rollback
    };

    // ------------------------------------------------------------------ Store
    class Store
    {
    public:
        // Opens (creating parents as needed) `path` (":memory:" allowed),
        // applies WAL + foreign_keys + busy_timeout pragmas, migrates the
        // schema to kSchemaVersion.
        static Store open(const std::string& path);
        ~Store();
        Store(Store&&) noexcept;
        Store& operator=(Store&&) noexcept;
        Store(const Store&) = delete;
        Store& operator=(const Store&) = delete;

        int userVersion() const;
        // Applies up/down migrations stepwise inside transactions.
        void migrateTo(int targetVersion);

        // Escape hatch for read-only queries; writes MUST go through Store.
        sqlite3* handle() const;

        // ---- albums -----------------------------------------------------
        std::int64_t insertAlbum(const AlbumRow& a);
        std::optional<AlbumRow> album(std::int64_t id) const;
        std::vector<AlbumRow> albums() const;
        std::optional<AlbumRow> albumByFolder(const std::string& folderPath) const;
        void updateAlbum(const AlbumRow& a); // by id (name/target/ab/settings)
        void deleteAlbum(std::int64_t id); // cascades

        // Folder-move (MM-T18): rewrites albums.folder_path and every owned
        // variants.path prefix old->new. Rolls back untouched on collision.
        RelocateResult relocateAlbumRoot(std::int64_t albumId,
                                         const std::string& oldFolder,
                                         const std::string& newFolder);

        // ---- tracks + variants ------------------------------------------
        std::int64_t insertTrack(const TrackRow& t);
        std::optional<TrackRow> track(std::int64_t id) const;
        std::vector<TrackRow> tracksForAlbum(std::int64_t albumId) const;
        void updateTrack(const TrackRow& t); // stem/display/excluded/trim by id
        void deleteTrack(std::int64_t id);

        // Inserts, or updates stats of the existing row sharing UNIQUE(path).
        std::int64_t upsertVariant(const VariantRow& v);
        std::optional<VariantRow> variant(std::int64_t id) const;
        std::optional<VariantRow> variantByPath(const std::string& path) const;
        std::vector<VariantRow> variantsForTrack(std::int64_t trackId) const;
        void setContentHash(std::int64_t variantId, const std::string& xxh64Hex);
        std::vector<VariantRow> variantsForStem(std::int64_t albumId, const std::string& stem) const;

        // ---- runs + accounting ------------------------------------------
        std::int64_t startRun(std::int64_t albumId, const std::string& trigger,
                              std::int64_t startedAtMs);
        // Closes the run and (when status=="done") writes one immutable
        // accounting row per outcome — unconditionally, no gating (AM §6).
        void finishRun(std::int64_t runId, std::int64_t finishedAtMs, const std::string& status,
                       int measured, int reused, int failed,
                       const std::vector<RunOutcome>& outcomes);
        std::optional<RunRow> run(std::int64_t runId) const;
        std::vector<RunRow> runsForAlbum(std::int64_t albumId) const; // newest first
        std::vector<AccountingRow> accountingForRun(std::int64_t runId) const;
        std::vector<AccountingRow> accountingAll() const; // future licensing sums these

        // ---- measurements (append-only) ----------------------------------
        std::int64_t insertMeasurement(const MeasurementRow& m);
        std::optional<MeasurementRow> measurement(std::int64_t id) const;
        // Latest ok measurement per track (views: MAX(run.started_at) WHERE
        // status='ok' — failed later runs never shadow history).
        std::optional<MeasurementRow> latestOkMeasurement(std::int64_t trackId) const;
        std::vector<MeasurementRow> measurementHistory(std::int64_t trackId) const; // oldest first
        std::vector<RunDiffRow> measurementDiff(std::int64_t albumId, std::int64_t runA,
                                                std::int64_t runB) const;

        // ---- series BLOBs -------------------------------------------------
        void writeSeries(const SeriesRow& s); // encodes via SeriesCodec
        std::optional<SeriesRow> readSeries(std::int64_t measurementId) const;
        // ADR-0003 retention: drop series rows outside the album's most
        // recent `keepRuns` runs (scalar stats stay forever).
        int pruneSeries(std::int64_t albumId, int keepRuns = 50);

        // ---- spots / acknowledgements / suggestions ----------------------
        std::int64_t insertSpot(const SpotRow& s);
        std::vector<SpotRow> spotsForTrack(std::int64_t trackId) const;
        void deleteSpot(std::int64_t id);

        void setAck(std::int64_t trackId, const std::string& alertKind, const std::string& column,
                    std::int64_t createdAtMs); // upsert
        void clearAck(std::int64_t trackId, const std::string& alertKind,
                      const std::string& column); // OQ-11 un-ack toggle
        std::vector<AckRow> acksForTrack(std::int64_t trackId) const;
        std::vector<AckRow> acksAll() const; // alerts panel

        std::int64_t insertSuggestion(const SuggestionRow& s);
        void setSuggestionDismissed(std::int64_t id, bool dismissed);
        std::vector<SuggestionRow> suggestionsForTrack(std::int64_t trackId) const;

        // ---- settings (kv) + recent albums -------------------------------
        void settingSet(const std::string& key, const std::string& value);
        std::optional<std::string> settingGet(const std::string& key) const;
        void settingErase(const std::string& key);
        void pushRecentAlbum(std::int64_t albumId, int maxEntries = 10); // OQ-19
        std::vector<std::int64_t> recentAlbums(int maxEntries = 10) const;

        // ---- incremental-refresh cache probe (ADR-0003) -------------------
        // Fast path: variant exists with same (size, mtime_ns) and has a
        // latest *untrimmed ok* measurement -> Hit. Equal size / differing
        // mtime, or same-stem copy-ins sharing size+mtime -> NeedsHash.
        CacheProbe probeCache(const std::string& path, std::int64_t size,
                              std::int64_t mtimeNs) const;
        // Secondary lookup after hashing: hash matches an existing variant's
        // stored content_hash with a reusable measurement -> Hit.
        CacheProbe probeCacheByHash(const std::string& xxh64Hex) const;

    private:
        struct Impl;
        explicit Store(std::unique_ptr<Impl>&& impl);
        std::unique_ptr<Impl> impl;
    };
} // namespace mm::store
