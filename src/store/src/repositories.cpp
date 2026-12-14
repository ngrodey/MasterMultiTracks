// DAO repository API (MM-T08) — every method here maps 1:1 to Store.h.
// Column order of the kSel* constants below is contract with the readXxx()
// readers in this file.
#include "detail.h"
#include "mm/store/SeriesCodec.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace mm::store
{
    namespace
    {
        constexpr const char* kSelAlbum =
            "SELECT id, name, folder_path, added_at, custom_target_lufs, ab_exclude_off, "
            "settings_json FROM albums";
        constexpr const char* kSelTrack =
            "SELECT id, album_id, stem, display_name, added_at, excluded, trim_in_ms, trim_out_ms "
            "FROM tracks";
        constexpr const char* kSelVariant =
            "SELECT id, track_id, path, format, codec_class, size, mtime_ns, content_hash, "
            "duration_ms, sample_rate, channels FROM variants";
        constexpr const char* kSelRun =
            "SELECT id, album_id, started_at, finished_at, trigger, status, measured, reused, "
            "failed FROM runs";
        // measurements always joined to runs (run_started_at column for views).
        constexpr const char* kSelMeas =
            "SELECT m.id, m.track_id, m.variant_id, m.run_id, m.trim_in_ms, m.trim_out_ms, "
            "m.integrated_lufs, m.lra_lu, m.true_peak_dbtp, m.sample_peak_dbfs, m.psr_db, "
            "m.st_max_lufs, m.band_sub_db, m.band_bass_db, m.band_lowmid_db, m.band_highmid_db, "
            "m.band_high_db, m.status, m.fail_reason, m.engine_ver, r.started_at "
            "FROM measurements m JOIN runs r ON r.id = m.run_id";
        constexpr const char* kSelSpot =
            "SELECT id, track_id, t_ms, freq_hz, note, color_tag, created_at FROM spots";
        constexpr const char* kSelAck =
            "SELECT id, track_id, alert_kind, \"column\", created_at FROM acknowledgements";
        constexpr const char* kSelSugg =
            "SELECT id, track_id, run_id, kind, body, dismissed FROM suggestions";
        constexpr const char* kSelAcct =
            "SELECT id, run_id, album_id, track_key, outcome, recorded_at FROM accounting_rows";

        // Latest untrimmed ok measurement id for a given variant (cache fast path).
        constexpr const char* kLatestOkForVariant =
            "SELECT m.id FROM measurements m WHERE m.variant_id = ? AND m.status = 'ok' "
            "AND m.trim_in_ms IS NULL AND m.trim_out_ms IS NULL "
            "ORDER BY m.id DESC LIMIT 1";

        // "Copy-in with preserved mtime" ambiguity: a different path, same stem,
        // same (size, mtime_ns) — the fast path cannot tell them apart.
        constexpr const char* kStemAmbiguity =
            "SELECT v.id, "
            "(SELECT m.id FROM measurements m WHERE m.variant_id = v.id AND m.status = 'ok' "
            " AND m.trim_in_ms IS NULL AND m.trim_out_ms IS NULL ORDER BY m.id DESC LIMIT 1) "
            "FROM variants v JOIN tracks t ON t.id = v.track_id "
            "WHERE t.stem = ? AND v.path <> ? AND v.size = ? AND v.mtime_ns = ?";

        std::string stemFromPath(const std::string& p)
        {
            const auto slash = p.find_last_of("\\/");
            std::string name = (slash == std::string::npos) ? p : p.substr(slash + 1);
            const auto dot = name.find_last_of('.');
            if (dot != std::string::npos)
                name = name.substr(0, dot);
            std::transform(name.begin(), name.end(), name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return name;
        }

        bool startsWith(const std::string& s, const std::string& prefix)
        {
            return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
        }

        // Tiny JSON int-array codec for settings.recent_albums ("[12,7,3]").
        std::vector<std::int64_t> parseIntArray(const std::string& json)
        {
            std::vector<std::int64_t> out;
            std::string cur;
            for (char c : json)
            {
                if (c >= '0' && c <= '9')
                    cur += c;
                else if (!cur.empty())
                {
                    out.push_back(std::stoll(cur));
                    cur.clear();
                }
            }
            if (!cur.empty())
                out.push_back(std::stoll(cur));
            return out;
        }

        std::string formatIntArray(const std::vector<std::int64_t>& v)
        {
            std::string out = "[";
            for (std::size_t i = 0; i < v.size(); ++i)
            {
                if (i != 0)
                    out += ',';
                out += std::to_string(v[i]);
            }
            return out + ']';
        }
    } // namespace

    // ------------------------------------------------------------ row readers
    AlbumRow readAlbum(Stmt& s)
    {
        AlbumRow r;
        r.id = s.colI64(0);
        r.name = s.colText(1);
        r.folderPath = s.colText(2);
        r.addedAtMs = s.colI64(3);
        r.customTargetLufs = s.colOptReal(4).value_or(0.0);
        r.hasCustomTarget = !s.colIsNull(4);
        r.abExcludeOff = s.colI64(5) != 0;
        r.settingsJson = s.colText(6);
        return r;
    }

    TrackRow readTrack(Stmt& s)
    {
        TrackRow r;
        r.id = s.colI64(0);
        r.albumId = s.colI64(1);
        r.stem = s.colText(2);
        r.displayName = s.colText(3);
        r.addedAtMs = s.colI64(4);
        r.excluded = s.colI64(5) != 0;
        r.trimInMs = s.colOptI64(6);
        r.trimOutMs = s.colOptI64(7);
        return r;
    }

    VariantRow readVariant(Stmt& s)
    {
        VariantRow r;
        r.id = s.colI64(0);
        r.trackId = s.colI64(1);
        r.path = s.colText(2);
        r.format = s.colText(3);
        r.codecClass = s.colText(4);
        r.size = s.colI64(5);
        r.mtimeNs = s.colI64(6);
        r.contentHash = s.colOptText(7);
        r.durationMs = s.colOptI64(8);
        r.sampleRate = s.colOptI64(9);
        r.channels = s.colOptI64(10);
        return r;
    }

    RunRow readRun(Stmt& s)
    {
        RunRow r;
        r.id = s.colI64(0);
        r.albumId = s.colI64(1);
        r.startedAtMs = s.colI64(2);
        r.finishedAtMs = s.colOptI64(3);
        r.trigger = s.colText(4);
        r.status = s.colText(5);
        r.measured = static_cast<int>(s.colI64(6));
        r.reused = static_cast<int>(s.colI64(7));
        r.failed = static_cast<int>(s.colI64(8));
        return r;
    }

    MeasurementRow readMeasurement(Stmt& s)
    {
        MeasurementRow r;
        r.id = s.colI64(0);
        r.trackId = s.colI64(1);
        r.variantId = s.colI64(2);
        r.runId = s.colI64(3);
        r.trimInMs = s.colOptI64(4);
        r.trimOutMs = s.colOptI64(5);
        r.integratedLufs = s.colOptReal(6).value_or(0.0);
        r.lraLu = s.colOptReal(7);
        r.truePeakDbtp = s.colOptReal(8).value_or(0.0);
        r.samplePeakDbfs = s.colOptReal(9);
        r.psrDb = s.colOptReal(10);
        r.stMaxLufs = s.colOptReal(11);
        r.bandSub = s.colOptReal(12);
        r.bandBass = s.colOptReal(13);
        r.bandLowmid = s.colOptReal(14);
        r.bandHighmid = s.colOptReal(15);
        r.bandHigh = s.colOptReal(16);
        r.status = s.colText(17);
        r.failReason = s.colOptText(18);
        r.engineVer = s.colI64(19);
        r.runStartedAtMs = s.colI64(20);
        return r;
    }

    SpotRow readSpot(Stmt& s)
    {
        SpotRow r;
        r.id = s.colI64(0);
        r.trackId = s.colI64(1);
        r.tMs = s.colI64(2);
        r.freqHz = s.colOptReal(3);
        r.note = s.colText(4);
        r.colorTag = s.colOptText(5);
        r.createdAtMs = s.colI64(6);
        return r;
    }

    AckRow readAck(Stmt& s)
    {
        AckRow r;
        r.id = s.colI64(0);
        r.trackId = s.colI64(1);
        r.alertKind = s.colText(2);
        r.column = s.colText(3);
        r.createdAtMs = s.colI64(4);
        return r;
    }

    SuggestionRow readSuggestion(Stmt& s)
    {
        SuggestionRow r;
        r.id = s.colI64(0);
        r.trackId = s.colI64(1);
        r.runId = s.colI64(2);
        r.kind = s.colText(3);
        r.body = s.colText(4);
        r.dismissed = s.colI64(5) != 0;
        return r;
    }

    AccountingRow readAccounting(Stmt& s)
    {
        AccountingRow r;
        r.id = s.colI64(0);
        r.runId = s.colI64(1);
        r.albumId = s.colI64(2);
        r.trackKey = s.colText(3);
        r.outcome = s.colText(4);
        r.recordedAtMs = s.colI64(5);
        return r;
    }

    // ------------------------------------------------------------------ albums
    std::int64_t Store::insertAlbum(const AlbumRow& a)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "INSERT INTO albums (name, folder_path, added_at, custom_target_lufs, "
               "ab_exclude_off, settings_json) VALUES (?,?,?,?,?,?)");
        s.bindText(1, a.name);
        s.bindText(2, a.folderPath);
        s.bindI64(3, a.addedAtMs);
        s.bindOptReal(4, a.hasCustomTarget ? std::optional<double>(a.customTargetLufs)
                                           : std::nullopt);
        s.bindI64(5, a.abExcludeOff ? 1 : 0);
        s.bindText(6, a.settingsJson);
        s.step();
        return sqlite3_last_insert_rowid(impl->db);
    }

    std::optional<AlbumRow> Store::album(std::int64_t id) const
    {
        Stmt s(impl->db, (std::string(kSelAlbum) + " WHERE id=?").c_str());
        s.bindI64(1, id);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        return readAlbum(s);
    }

    std::vector<AlbumRow> Store::albums() const
    {
        std::vector<AlbumRow> out;
        Stmt s(impl->db, (std::string(kSelAlbum) + " ORDER BY id").c_str());
        while (s.step() == SQLITE_ROW)
            out.push_back(readAlbum(s));
        return out;
    }

    std::optional<AlbumRow> Store::albumByFolder(const std::string& folderPath) const
    {
        Stmt s(impl->db, (std::string(kSelAlbum) + " WHERE folder_path=?").c_str());
        s.bindText(1, folderPath);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        return readAlbum(s);
    }

    void Store::updateAlbum(const AlbumRow& a)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "UPDATE albums SET name=?, folder_path=?, custom_target_lufs=?, "
               "ab_exclude_off=?, settings_json=? WHERE id=?");
        s.bindText(1, a.name);
        s.bindText(2, a.folderPath);
        s.bindOptReal(3, a.hasCustomTarget ? std::optional<double>(a.customTargetLufs)
                                           : std::nullopt);
        s.bindI64(4, a.abExcludeOff ? 1 : 0);
        s.bindText(5, a.settingsJson);
        s.bindI64(6, a.id);
        s.step();
        if (sqlite3_changes(impl->db) == 0)
            throw StoreError("updateAlbum: no album id " + std::to_string(a.id));
    }

    void Store::deleteAlbum(std::int64_t id)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db, "DELETE FROM albums WHERE id=?");
        s.bindI64(1, id);
        s.step();
    }

    RelocateResult Store::relocateAlbumRoot(std::int64_t albumId, const std::string& oldFolder,
                                            const std::string& newFolder)
    {
        std::lock_guard lock(impl->writeMtx);
        RelocateResult res;
        auto a = album(albumId);
        if (!a.has_value())
            throw StoreError("relocateAlbumRoot: no album id " + std::to_string(albumId));
        if (a->folderPath != oldFolder)
            throw StoreError("relocateAlbumRoot: album root is '" + a->folderPath
                             + "', not '" + oldFolder + "'");

        Txn txn(impl->db);
        std::vector<std::pair<std::int64_t, std::string>> rewrites; // variant id -> new path
        {
            Stmt q(impl->db, "SELECT id, path FROM variants WHERE track_id IN "
                             "(SELECT id FROM tracks WHERE album_id=?)");
            q.bindI64(1, albumId);
            while (q.step() == SQLITE_ROW)
            {
                const auto vid = q.colI64(0);
                const auto path = q.colText(1);
                if (startsWith(path, oldFolder))
                    rewrites.emplace_back(vid, newFolder + path.substr(oldFolder.size()));
            }
        }
        for (const auto& [vid, newPath] : rewrites)
        {
            Stmt c(impl->db, "SELECT id FROM variants WHERE path=? AND id<>?");
            c.bindText(1, newPath);
            c.bindI64(2, vid);
            if (c.step() == SQLITE_ROW)
                res.collisions.push_back(newPath);
        }
        if (!res.collisions.empty())
            return res; // txn destructor rolls back; DB untouched

        {
            Stmt u(impl->db, "UPDATE albums SET folder_path=? WHERE id=?");
            u.bindText(1, newFolder);
            u.bindI64(2, albumId);
            u.step();
            Stmt uv(impl->db, "UPDATE variants SET path=? WHERE id=?");
            for (const auto& [vid, newPath] : rewrites)
            {
                uv.bindText(1, newPath);
                uv.bindI64(2, vid);
                uv.step();
                sqlite3_reset(uv.raw());
            }
            res.variantsRewritten = static_cast<int>(rewrites.size());
        }
        txn.commit();
        res.applied = true;
        return res;
    }

    // ------------------------------------------------------- tracks/variants
    std::int64_t Store::insertTrack(const TrackRow& t)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "INSERT INTO tracks (album_id, stem, display_name, added_at, excluded, trim_in_ms, "
               "trim_out_ms) VALUES (?,?,?,?,?,?,?)");
        s.bindI64(1, t.albumId);
        s.bindText(2, t.stem);
        s.bindText(3, t.displayName);
        s.bindI64(4, t.addedAtMs);
        s.bindI64(5, t.excluded ? 1 : 0);
        s.bindOptI64(6, t.trimInMs);
        s.bindOptI64(7, t.trimOutMs);
        s.step();
        return sqlite3_last_insert_rowid(impl->db);
    }

    std::optional<TrackRow> Store::track(std::int64_t id) const
    {
        Stmt s(impl->db, (std::string(kSelTrack) + " WHERE id=?").c_str());
        s.bindI64(1, id);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        return readTrack(s);
    }

    std::vector<TrackRow> Store::tracksForAlbum(std::int64_t albumId) const
    {
        std::vector<TrackRow> out;
        Stmt s(impl->db, (std::string(kSelTrack) + " WHERE album_id=? ORDER BY id").c_str());
        s.bindI64(1, albumId);
        while (s.step() == SQLITE_ROW)
            out.push_back(readTrack(s));
        return out;
    }

    void Store::updateTrack(const TrackRow& t)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "UPDATE tracks SET stem=?, display_name=?, excluded=?, trim_in_ms=?, trim_out_ms=? "
               "WHERE id=?");
        s.bindText(1, t.stem);
        s.bindText(2, t.displayName);
        s.bindI64(3, t.excluded ? 1 : 0);
        s.bindOptI64(4, t.trimInMs);
        s.bindOptI64(5, t.trimOutMs);
        s.bindI64(6, t.id);
        s.step();
        if (sqlite3_changes(impl->db) == 0)
            throw StoreError("updateTrack: no track id " + std::to_string(t.id));
    }

    void Store::deleteTrack(std::int64_t id)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db, "DELETE FROM tracks WHERE id=?");
        s.bindI64(1, id);
        s.step();
    }

    std::int64_t Store::upsertVariant(const VariantRow& v)
    {
        std::lock_guard lock(impl->writeMtx);
        // UNIQUE(path): re-scan refreshes stats in place; content_hash is kept
        // (stale hashes get rewritten by the tie-break path in probeCache).
        Stmt s(impl->db,
               "INSERT INTO variants (track_id, path, format, codec_class, size, mtime_ns, "
               "content_hash, duration_ms, sample_rate, channels) VALUES (?,?,?,?,?,?,?,?,?,?) "
               "ON CONFLICT(path) DO UPDATE SET track_id=excluded.track_id, "
               "format=excluded.format, codec_class=excluded.codec_class, size=excluded.size, "
               "mtime_ns=excluded.mtime_ns, duration_ms=excluded.duration_ms, "
               "sample_rate=excluded.sample_rate, channels=excluded.channels");
        s.bindI64(1, v.trackId);
        s.bindText(2, v.path);
        s.bindText(3, v.format);
        s.bindText(4, v.codecClass);
        s.bindI64(5, v.size);
        s.bindI64(6, v.mtimeNs);
        s.bindOptText(7, v.contentHash);
        s.bindOptI64(8, v.durationMs);
        s.bindOptI64(9, v.sampleRate);
        s.bindOptI64(10, v.channels);
        s.step();
        Stmt q(impl->db, "SELECT id FROM variants WHERE path=?");
        q.bindText(1, v.path);
        q.step();
        return q.colI64(0);
    }

    std::optional<VariantRow> Store::variant(std::int64_t id) const
    {
        Stmt s(impl->db, (std::string(kSelVariant) + " WHERE id=?").c_str());
        s.bindI64(1, id);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        return readVariant(s);
    }

    std::optional<VariantRow> Store::variantByPath(const std::string& path) const
    {
        Stmt s(impl->db, (std::string(kSelVariant) + " WHERE path=?").c_str());
        s.bindText(1, path);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        return readVariant(s);
    }

    std::vector<VariantRow> Store::variantsForTrack(std::int64_t trackId) const
    {
        std::vector<VariantRow> out;
        Stmt s(impl->db, (std::string(kSelVariant) + " WHERE track_id=? ORDER BY id").c_str());
        s.bindI64(1, trackId);
        while (s.step() == SQLITE_ROW)
            out.push_back(readVariant(s));
        return out;
    }

    void Store::setContentHash(std::int64_t variantId, const std::string& xxh64Hex)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db, "UPDATE variants SET content_hash=? WHERE id=?");
        s.bindText(1, xxh64Hex);
        s.bindI64(2, variantId);
        s.step();
    }

    std::vector<VariantRow> Store::variantsForStem(std::int64_t albumId,
                                                   const std::string& stem) const
    {
        std::vector<VariantRow> out;
        Stmt s(impl->db,
               (std::string(kSelVariant)
                + " WHERE track_id IN (SELECT id FROM tracks WHERE album_id=? AND stem=?)"
                  " ORDER BY id")
                   .c_str());
        s.bindI64(1, albumId);
        s.bindText(2, stem);
        while (s.step() == SQLITE_ROW)
            out.push_back(readVariant(s));
        return out;
    }

    // ------------------------------------------------ runs + accounting (AM §6)
    std::int64_t Store::startRun(std::int64_t albumId, const std::string& trigger,
                                 std::int64_t startedAtMs)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "INSERT INTO runs (album_id, started_at, trigger) VALUES (?,?,?)");
        s.bindI64(1, albumId);
        s.bindI64(2, startedAtMs);
        s.bindText(3, trigger);
        s.step();
        return sqlite3_last_insert_rowid(impl->db);
    }

    void Store::finishRun(std::int64_t runId, std::int64_t finishedAtMs,
                          const std::string& status, int measured, int reused, int failed,
                          const std::vector<RunOutcome>& outcomes)
    {
        std::lock_guard lock(impl->writeMtx);
        Txn txn(impl->db);
        std::int64_t albumId = 0;
        {
            Stmt q(impl->db, "SELECT album_id, status FROM runs WHERE id=?");
            q.bindI64(1, runId);
            if (q.step() != SQLITE_ROW)
                throw StoreError("finishRun: no run id " + std::to_string(runId));
            if (q.colText(1) != "open")
                throw StoreError("finishRun: run " + std::to_string(runId) + " not open");
            albumId = q.colI64(0);
        }
        {
            Stmt u(impl->db,
                   "UPDATE runs SET finished_at=?, status=?, measured=?, reused=?, failed=? "
                   "WHERE id=?");
            u.bindI64(1, finishedAtMs);
            u.bindText(2, status);
            u.bindI64(3, measured);
            u.bindI64(4, reused);
            u.bindI64(5, failed);
            u.bindI64(6, runId);
            u.step();
        }
        if (status == "done")
        {
            // AM §6: every completed run writes one immutable accounting row
            // per track outcome — unconditionally (no gating at MVP).
            Stmt a(impl->db,
                   "INSERT INTO accounting_rows (run_id, album_id, track_key, outcome, "
                   "recorded_at) VALUES (?,?,?,?,?)");
            for (const auto& o : outcomes)
            {
                a.bindI64(1, runId);
                a.bindI64(2, albumId);
                a.bindText(3, o.trackKey);
                a.bindText(4, o.outcome);
                a.bindI64(5, finishedAtMs);
                a.step();
                sqlite3_reset(a.raw());
            }
        }
        txn.commit();
    }

    std::optional<RunRow> Store::run(std::int64_t runId) const
    {
        Stmt s(impl->db, (std::string(kSelRun) + " WHERE id=?").c_str());
        s.bindI64(1, runId);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        return readRun(s);
    }

    std::vector<RunRow> Store::runsForAlbum(std::int64_t albumId) const
    {
        std::vector<RunRow> out;
        Stmt s(impl->db,
               (std::string(kSelRun) + " WHERE album_id=? ORDER BY started_at DESC, id DESC")
                   .c_str());
        s.bindI64(1, albumId);
        while (s.step() == SQLITE_ROW)
            out.push_back(readRun(s));
        return out;
    }

    std::vector<AccountingRow> Store::accountingForRun(std::int64_t runId) const
    {
        std::vector<AccountingRow> out;
        Stmt s(impl->db, (std::string(kSelAcct) + " WHERE run_id=? ORDER BY id").c_str());
        s.bindI64(1, runId);
        while (s.step() == SQLITE_ROW)
            out.push_back(readAccounting(s));
        return out;
    }

    std::vector<AccountingRow> Store::accountingAll() const
    {
        std::vector<AccountingRow> out;
        Stmt s(impl->db, (std::string(kSelAcct) + " ORDER BY id").c_str());
        while (s.step() == SQLITE_ROW)
            out.push_back(readAccounting(s));
        return out;
    }

    // ------------------------------------------- measurements (append-only)
    std::int64_t Store::insertMeasurement(const MeasurementRow& m)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "INSERT INTO measurements (track_id, variant_id, run_id, trim_in_ms, trim_out_ms, "
               "integrated_lufs, lra_lu, true_peak_dbtp, sample_peak_dbfs, psr_db, st_max_lufs, "
               "band_sub_db, band_bass_db, band_lowmid_db, band_highmid_db, band_high_db, "
               "status, fail_reason, engine_ver) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
        s.bindI64(1, m.trackId);
        s.bindI64(2, m.variantId);
        s.bindI64(3, m.runId);
        s.bindOptI64(4, m.trimInMs);
        s.bindOptI64(5, m.trimOutMs);
        s.bindReal(6, m.integratedLufs);
        s.bindOptReal(7, m.lraLu);
        s.bindReal(8, m.truePeakDbtp);
        s.bindOptReal(9, m.samplePeakDbfs);
        s.bindOptReal(10, m.psrDb);
        s.bindOptReal(11, m.stMaxLufs);
        s.bindOptReal(12, m.bandSub);
        s.bindOptReal(13, m.bandBass);
        s.bindOptReal(14, m.bandLowmid);
        s.bindOptReal(15, m.bandHighmid);
        s.bindOptReal(16, m.bandHigh);
        s.bindText(17, m.status);
        s.bindOptText(18, m.failReason);
        s.bindI64(19, m.engineVer);
        s.step();
        return sqlite3_last_insert_rowid(impl->db);
    }

    std::optional<MeasurementRow> Store::measurement(std::int64_t id) const
    {
        Stmt s(impl->db, (std::string(kSelMeas) + " WHERE m.id=?").c_str());
        s.bindI64(1, id);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        return readMeasurement(s);
    }

    std::optional<MeasurementRow> Store::latestOkMeasurement(std::int64_t trackId) const
    {
        Stmt s(impl->db,
               (std::string(kSelMeas)
                + " WHERE m.track_id=? AND m.status='ok' ORDER BY r.started_at DESC, m.id DESC "
                  "LIMIT 1")
                   .c_str());
        s.bindI64(1, trackId);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        return readMeasurement(s);
    }

    std::vector<MeasurementRow> Store::measurementHistory(std::int64_t trackId) const
    {
        std::vector<MeasurementRow> out;
        Stmt s(impl->db,
               (std::string(kSelMeas)
                + " WHERE m.track_id=? ORDER BY r.started_at ASC, m.id ASC")
                   .c_str());
        s.bindI64(1, trackId);
        while (s.step() == SQLITE_ROW)
            out.push_back(readMeasurement(s));
        return out;
    }

    std::vector<RunDiffRow> Store::measurementDiff(std::int64_t albumId, std::int64_t runA,
                                                   std::int64_t runB) const
    {
        std::vector<RunDiffRow> out;
        Stmt qTracks(impl->db, "SELECT id, stem FROM tracks WHERE album_id=? ORDER BY id");
        qTracks.bindI64(1, albumId);
        Stmt qLatest(impl->db,
                     (std::string(kSelMeas)
                      + " WHERE m.track_id=? AND m.run_id=? AND m.status='ok' "
                        "ORDER BY m.id DESC LIMIT 1")
                         .c_str());
        while (qTracks.step() == SQLITE_ROW)
        {
            RunDiffRow row;
            row.trackId = qTracks.colI64(0);
            row.stem = qTracks.colText(1);
            for (int pass = 0; pass < 2; ++pass)
            {
                const std::int64_t run = (pass == 0) ? runA : runB;
                sqlite3_reset(qLatest.raw());
                qLatest.bindI64(1, row.trackId);
                qLatest.bindI64(2, run);
                if (qLatest.step() == SQLITE_ROW)
                {
                    auto m = readMeasurement(qLatest);
                    if (pass == 0)
                        row.before = m;
                    else
                        row.after = m;
                }
            }
            out.push_back(std::move(row));
        }
        return out;
    }

    // ------------------------------------------------------------ series BLOBs
    void Store::writeSeries(const SeriesRow& s)
    {
        std::lock_guard lock(impl->writeMtx);
        const auto momentary = encodeF32Array(s.momentaryDb);
        const auto shortTerm = encodeF32Array(s.shortTermDb);
        const auto msLinear = encodeF32Array(s.msLinear);
        Stmt q(impl->db,
               "INSERT OR REPLACE INTO series (measurement_id, grid_ms, momentary_db, "
               "shortterm_db, ms_linear, wave_peak, wave_rms, band_frames, spectrum_frames, "
               "sample_rate) VALUES (?,?,?,?,?,?,?,?,?,?)");
        q.bindI64(1, s.measurementId);
        q.bindI64(2, s.gridMs);
        q.bindBlob(3, momentary.data(), static_cast<int>(momentary.size())); // NOT NULL cols:
        q.bindBlob(4, shortTerm.data(), static_cast<int>(shortTerm.size())); // empty vector ->
        q.bindBlob(5, msLinear.data(), static_cast<int>(msLinear.size())); // zero-length BLOB
        if (s.wavePeak.empty())
            sqlite3_bind_null(q.raw(), 6);
        else
        {
            const auto b = encodeI16Array(s.wavePeak);
            q.bindBlob(6, b.data(), static_cast<int>(b.size()));
        }
        if (s.waveRms.empty())
            sqlite3_bind_null(q.raw(), 7);
        else
        {
            const auto b = encodeI16Array(s.waveRms);
            q.bindBlob(7, b.data(), static_cast<int>(b.size()));
        }
        if (s.bandFrames.empty())
            sqlite3_bind_null(q.raw(), 8);
        else
        {
            const auto b = encodeBandFrames5(s.bandFrames);
            q.bindBlob(8, b.data(), static_cast<int>(b.size()));
        }
        if (s.spectrumFrames.empty())
            sqlite3_bind_null(q.raw(), 9);
        else
        {
            const auto b = encodeU16Array(s.spectrumFrames);
            q.bindBlob(9, b.data(), static_cast<int>(b.size()));
        }
        q.bindI64(10, s.sampleRate);
        q.step();
    }

    std::optional<SeriesRow> Store::readSeries(std::int64_t measurementId) const
    {
        Stmt s(impl->db,
               "SELECT measurement_id, grid_ms, momentary_db, shortterm_db, ms_linear, wave_peak, "
               "wave_rms, band_frames, spectrum_frames, sample_rate FROM series "
               "WHERE measurement_id=?");
        s.bindI64(1, measurementId);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        SeriesRow r;
        r.measurementId = s.colI64(0);
        r.gridMs = static_cast<int>(s.colI64(1));
        // Explicit temporaries: decode args must not depend on unspecified
        // argument-evaluation order around the nbytes out-param.
        int nb = 0;
        const void* p = s.colBlob(2, nb);
        r.momentaryDb = decodeF32Array(p, nb);
        p = s.colBlob(3, nb);
        r.shortTermDb = decodeF32Array(p, nb);
        p = s.colBlob(4, nb);
        r.msLinear = decodeF32Array(p, nb);
        p = s.colIsNull(5) ? nullptr : s.colBlob(5, nb);
        r.wavePeak = p != nullptr ? decodeI16Array(p, nb) : std::vector<std::int16_t>{};
        p = s.colIsNull(6) ? nullptr : s.colBlob(6, nb);
        r.waveRms = p != nullptr ? decodeI16Array(p, nb) : std::vector<std::int16_t>{};
        p = s.colIsNull(7) ? nullptr : s.colBlob(7, nb);
        r.bandFrames = p != nullptr ? decodeBandFrames5(p, nb)
                                    : std::vector<std::vector<float>>{};
        p = s.colIsNull(8) ? nullptr : s.colBlob(8, nb);
        r.spectrumFrames = p != nullptr ? decodeU16Array(p, nb)
                                        : std::vector<std::uint16_t>{};
        r.sampleRate = static_cast<int>(s.colI64(9));
        return r;
    }

    int Store::pruneSeries(std::int64_t albumId, int keepRuns)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "DELETE FROM series WHERE measurement_id IN ("
               " SELECT m.id FROM measurements m JOIN runs r ON r.id=m.run_id"
               " WHERE r.album_id=? AND r.id NOT IN"
               " (SELECT id FROM runs WHERE album_id=? ORDER BY started_at DESC, id DESC LIMIT ?))");
        s.bindI64(1, albumId);
        s.bindI64(2, albumId);
        s.bindI64(3, keepRuns);
        s.step();
        return sqlite3_changes(impl->db);
    }

    // ------------------------------------ spots / acknowledgements / suggestions
    std::int64_t Store::insertSpot(const SpotRow& sp)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "INSERT INTO spots (track_id, t_ms, freq_hz, note, color_tag, created_at) "
               "VALUES (?,?,?,?,?,?)");
        s.bindI64(1, sp.trackId);
        s.bindI64(2, sp.tMs);
        s.bindOptReal(3, sp.freqHz);
        s.bindText(4, sp.note);
        s.bindOptText(5, sp.colorTag);
        s.bindI64(6, sp.createdAtMs);
        s.step();
        return sqlite3_last_insert_rowid(impl->db);
    }

    std::vector<SpotRow> Store::spotsForTrack(std::int64_t trackId) const
    {
        std::vector<SpotRow> out;
        Stmt s(impl->db, (std::string(kSelSpot) + " WHERE track_id=? ORDER BY t_ms, id").c_str());
        s.bindI64(1, trackId);
        while (s.step() == SQLITE_ROW)
            out.push_back(readSpot(s));
        return out;
    }

    void Store::deleteSpot(std::int64_t id)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db, "DELETE FROM spots WHERE id=?");
        s.bindI64(1, id);
        s.step();
    }

    void Store::setAck(std::int64_t trackId, const std::string& alertKind,
                       const std::string& column, std::int64_t createdAtMs)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "INSERT INTO acknowledgements (track_id, alert_kind, \"column\", created_at) "
               "VALUES (?,?,?,?) ON CONFLICT(track_id, alert_kind, \"column\") DO UPDATE SET "
               "created_at=excluded.created_at");
        s.bindI64(1, trackId);
        s.bindText(2, alertKind);
        s.bindText(3, column);
        s.bindI64(4, createdAtMs);
        s.step();
    }

    void Store::clearAck(std::int64_t trackId, const std::string& alertKind,
                         const std::string& column)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "DELETE FROM acknowledgements WHERE track_id=? AND alert_kind=? AND \"column\"=?");
        s.bindI64(1, trackId);
        s.bindText(2, alertKind);
        s.bindText(3, column);
        s.step();
    }

    std::vector<AckRow> Store::acksForTrack(std::int64_t trackId) const
    {
        std::vector<AckRow> out;
        Stmt s(impl->db, (std::string(kSelAck) + " WHERE track_id=? ORDER BY id").c_str());
        s.bindI64(1, trackId);
        while (s.step() == SQLITE_ROW)
            out.push_back(readAck(s));
        return out;
    }

    std::vector<AckRow> Store::acksAll() const
    {
        std::vector<AckRow> out;
        Stmt s(impl->db, (std::string(kSelAck) + " ORDER BY id").c_str());
        while (s.step() == SQLITE_ROW)
            out.push_back(readAck(s));
        return out;
    }

    std::int64_t Store::insertSuggestion(const SuggestionRow& sg)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "INSERT INTO suggestions (track_id, run_id, kind, body, dismissed) VALUES (?,?,?,?,?)");
        s.bindI64(1, sg.trackId);
        s.bindI64(2, sg.runId);
        s.bindText(3, sg.kind);
        s.bindText(4, sg.body);
        s.bindI64(5, sg.dismissed ? 1 : 0);
        s.step();
        return sqlite3_last_insert_rowid(impl->db);
    }

    void Store::setSuggestionDismissed(std::int64_t id, bool dismissed)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db, "UPDATE suggestions SET dismissed=? WHERE id=?");
        s.bindI64(1, dismissed ? 1 : 0);
        s.bindI64(2, id);
        s.step();
    }

    std::vector<SuggestionRow> Store::suggestionsForTrack(std::int64_t trackId) const
    {
        std::vector<SuggestionRow> out;
        Stmt s(impl->db, (std::string(kSelSugg) + " WHERE track_id=? ORDER BY id").c_str());
        s.bindI64(1, trackId);
        while (s.step() == SQLITE_ROW)
            out.push_back(readSuggestion(s));
        return out;
    }

    // ---------------------------------------------------- settings + recents
    void Store::settingSet(const std::string& key, const std::string& value)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db,
               "INSERT INTO settings (key, value) VALUES (?,?) ON CONFLICT(key) DO UPDATE SET "
               "value=excluded.value");
        s.bindText(1, key);
        s.bindText(2, value);
        s.step();
    }

    std::optional<std::string> Store::settingGet(const std::string& key) const
    {
        Stmt s(impl->db, "SELECT value FROM settings WHERE key=?");
        s.bindText(1, key);
        if (s.step() != SQLITE_ROW)
            return std::nullopt;
        return s.colText(0);
    }

    void Store::settingErase(const std::string& key)
    {
        std::lock_guard lock(impl->writeMtx);
        Stmt s(impl->db, "DELETE FROM settings WHERE key=?");
        s.bindText(1, key);
        s.step();
    }

    void Store::pushRecentAlbum(std::int64_t albumId, int maxEntries)
    {
        auto list = recentAlbums(maxEntries);
        list.erase(std::remove(list.begin(), list.end(), albumId), list.end());
        list.insert(list.begin(), albumId);
        if (static_cast<int>(list.size()) > maxEntries)
            list.resize(static_cast<std::size_t>(maxEntries));
        settingSet("recent_albums", formatIntArray(list));
    }

    std::vector<std::int64_t> Store::recentAlbums(int maxEntries) const
    {
        const auto raw = settingGet("recent_albums");
        if (!raw.has_value())
            return {};
        auto list = parseIntArray(*raw);
        if (static_cast<int>(list.size()) > maxEntries)
            list.resize(static_cast<std::size_t>(maxEntries));
        return list;
    }

    // ------------------------------------------------------- cache probe (ADR-0003)
    CacheProbe Store::probeCache(const std::string& path, std::int64_t size,
                                 std::int64_t mtimeNs) const
    {
        CacheProbe res;
        Stmt q(impl->db,
               "SELECT v.id, v.size, v.mtime_ns, "
               "(SELECT m.id FROM measurements m WHERE m.variant_id = v.id AND m.status = 'ok' "
               " AND m.trim_in_ms IS NULL AND m.trim_out_ms IS NULL ORDER BY m.id DESC LIMIT 1) "
               "FROM variants v WHERE v.path = ?");
        q.bindText(1, path);
        if (q.step() == SQLITE_ROW)
        {
            res.variantId = q.colI64(0);
            const auto oldSize = q.colI64(1);
            const auto oldMtime = q.colI64(2);
            const auto measId = q.colOptI64(3).value_or(0);
            if (oldSize == size && oldMtime == mtimeNs && measId != 0)
            {
                res.verdict = CacheProbe::Verdict::Hit; // (size, mtime_ns) fast path
                res.measurementId = measId;
                return res;
            }
            if (oldSize == size && oldMtime != mtimeNs)
            {
                // Same length, changed mtime: content hash decides (copy-in or
                // genuine edit). Caller xxh64s, compares/stores via
                // setContentHash, then probes again through the fast path.
                res.verdict = CacheProbe::Verdict::NeedsHash;
                return res;
            }
        }
        // No exact identity hit: same-stem copy-in with preserved (size,mtime)?
        Stmt amb(impl->db, kStemAmbiguity);
        amb.bindText(1, stemFromPath(path));
        amb.bindText(2, path);
        amb.bindI64(3, size);
        amb.bindI64(4, mtimeNs);
        while (amb.step() == SQLITE_ROW)
        {
            if (amb.colOptI64(1).value_or(0) != 0)
            {
                res.verdict = CacheProbe::Verdict::NeedsHash;
                return res;
            }
        }
        return res; // Miss
    }

    CacheProbe Store::probeCacheByHash(const std::string& xxh64Hex) const
    {
        CacheProbe res;
        Stmt q(impl->db,
               "SELECT v.id, "
               "(SELECT m.id FROM measurements m WHERE m.variant_id = v.id AND m.status = 'ok' "
               " AND m.trim_in_ms IS NULL AND m.trim_out_ms IS NULL ORDER BY m.id DESC LIMIT 1) "
               "FROM variants v WHERE v.content_hash = ? ORDER BY v.id");
        q.bindText(1, xxh64Hex);
        while (q.step() == SQLITE_ROW)
        {
            const auto vid = q.colI64(0);
            const auto measId = q.colOptI64(1).value_or(0);
            if (res.variantId == 0)
                res.variantId = vid;
            if (measId != 0)
            {
                res.verdict = CacheProbe::Verdict::Hit;
                res.variantId = vid;
                res.measurementId = measId;
                return res;
            }
        }
        return res; // Miss (variantId set if the hash itself is known)
    }
} // namespace mm::store
