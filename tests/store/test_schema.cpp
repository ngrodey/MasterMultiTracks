// Schema v1 applied on open: tables/indexes/pragmas (MM-T08; DDL source:
// docs/architecture/02-analysis/storage-schema.md).
#include "test_util.h"

#include <sqlite3.h>
#include <set>
#include <stdexcept>
#include <string>

using mm::store::Store;
using mm::store::StoreError;
using mm::store::TrackRow;

namespace
{
    void rawExec(sqlite3* db, const char* sql) // throws on error (trigger/FK probes)
    {
        char* err = nullptr;
        if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK)
        {
            const std::string msg = err != nullptr ? err : "exec failed";
            sqlite3_free(err);
            throw std::runtime_error(msg);
        }
    }

    std::set<std::string> objects(sqlite3* db, const char* type)
    {
        std::set<std::string> names;
        const std::string sql =
            std::string("SELECT name FROM sqlite_master WHERE type='") + type + "'";
        sqlite3_stmt* s = nullptr;
        sqlite3_prepare_v2(db, sql.c_str(), -1, &s, nullptr);
        while (sqlite3_step(s) == SQLITE_ROW)
            names.insert(reinterpret_cast<const char*>(sqlite3_column_text(s, 0)));
        sqlite3_finalize(s);
        return names;
    }

    int pragmaInt(sqlite3* db, const char* pragma)
    {
        sqlite3_stmt* s = nullptr;
        const std::string sql = std::string("PRAGMA ") + pragma;
        sqlite3_prepare_v2(db, sql.c_str(), -1, &s, nullptr);
        int v = -1;
        if (sqlite3_step(s) == SQLITE_ROW)
            v = sqlite3_column_int(s, 0);
        sqlite3_finalize(s);
        return v;
    }

    std::string pragmaText(sqlite3* db, const char* pragma)
    {
        sqlite3_stmt* s = nullptr;
        const std::string sql = std::string("PRAGMA ") + pragma;
        sqlite3_prepare_v2(db, sql.c_str(), -1, &s, nullptr);
        std::string v;
        if (sqlite3_step(s) == SQLITE_ROW)
            v = reinterpret_cast<const char*>(sqlite3_column_text(s, 0));
        sqlite3_finalize(s);
        return v;
    }
} // namespace

int main()
{
    try {
    tst::TempDb tmp("schema");
    {
        auto db = Store::open(tmp.file());

        tst::check(db.userVersion() == 1, "user_version == 1 after open");
        tst::check(pragmaText(db.handle(), "journal_mode") == "wal", "WAL journal active");
        tst::check(pragmaInt(db.handle(), "foreign_keys") == 1, "foreign_keys ON");

        const auto tables = objects(db.handle(), "table");
        for (const char* t : {"albums", "tracks", "variants", "runs", "measurements", "series",
                              "spots", "acknowledgements", "suggestions", "settings",
                              "reference_links", "accounting_rows"})
            tst::check(tables.count(t) == 1, (std::string("table exists: ") + t).c_str());

        const auto idx = objects(db.handle(), "index");
        tst::check(idx.count("ix_meas_track_run") == 1, "index ix_meas_track_run");

        // Append-only triggers exist and fire (scope: "append-only measurements").
        bool blocked = false;
        try
        {
            rawExec(db.handle(),
                    "INSERT INTO albums (name, folder_path, added_at) VALUES ('x','C:\\x',1);");
            rawExec(db.handle(),
                    "INSERT INTO tracks (album_id, stem, display_name, added_at) VALUES (1,'s',"
                    "'S',1);");
            rawExec(db.handle(),
                    "INSERT INTO runs (album_id, started_at, trigger) VALUES (1,1,'initial');");
            rawExec(db.handle(),
                    "INSERT INTO variants (track_id, path, format, codec_class, size, mtime_ns) "
                    "VALUES (1,'C:\\x\\s.wav','wav','lossless',1,1);");
            rawExec(db.handle(),
                    "INSERT INTO measurements (track_id, variant_id, run_id, integrated_lufs, "
                    "true_peak_dbtp, engine_ver) VALUES (1,1,1,-10.0,-1.0,1);");
            rawExec(db.handle(), "UPDATE measurements SET integrated_lufs = 0;");
        }
        catch (const std::exception&)
        {
            blocked = true;
        }
        tst::check(blocked, "UPDATE on measurements blocked by append-only trigger");

        // FK enforcement is live (schema pragma, not app discipline).
        bool fkFail = false;
        try
        {
            TrackRow ghost;
            ghost.albumId = 999; // nonexistent album
            ghost.stem = "ghost";
            ghost.displayName = "Ghost";
            ghost.addedAtMs = 1;
            db.insertTrack(ghost);
        }
        catch (const StoreError&)
        {
            fkFail = true;
        }
        tst::check(fkFail, "foreign key violation surfaces on insert");
    }

    // Reopen is idempotent (migration must not re-run / error on existing tables).
    auto again = Store::open(tmp.file());
    tst::check(again.userVersion() == 1, "reopen keeps user_version 1");
    tst::check(again.albums().size() == 1, "reopen preserves data (1 album)");

    tst::done("store-schema");
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL UNCAUGHT: %s\n", e.what());
        ++tst::failures;
    }
    return tst::failures;
}
