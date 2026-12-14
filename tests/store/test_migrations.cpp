// Migration up/down (MM-T08 done-criterion: "migration up/down tests").
#include "test_util.h"

#include <sqlite3.h>

using mm::store::AlbumRow;
using mm::store::Store;

namespace
{
    int tableCount(sqlite3* db)
    {
        sqlite3_stmt* s = nullptr;
        sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM sqlite_master WHERE type='table'", -1, &s,
                           nullptr);
        int n = -1;
        if (sqlite3_step(s) == SQLITE_ROW)
            n = sqlite3_column_int(s, 0);
        sqlite3_finalize(s);
        return n;
    }
} // namespace

int main()
{
    try {
    tst::TempDb tmp("mig");

    {
        auto db = Store::open(tmp.file());
        tst::check(db.userVersion() == 1, "fresh DB migrates to v1");

        AlbumRow a;
        a.name = "KeepMe";
        a.folderPath = "D:\\albums\\keep";
        a.addedAtMs = 100;
        const auto id = db.insertAlbum(a);
        tst::check(id > 0, "album inserted before down-migration");

        // Down: v1 -> v0 drops every object.
        db.migrateTo(0);
        tst::check(db.userVersion() == 0, "down migration sets user_version 0");
        tst::check(tableCount(db.handle()) == 0, "down migration dropped all tables");

        // Up again: schema rebuilt, empty (down is destructive).
        db.migrateTo(1);
        tst::check(db.userVersion() == 1, "re-migration to v1");
        tst::check(db.albums().empty(), "rebuilt schema is empty");

        // Idempotence: migrateTo(current) is a no-op.
        db.migrateTo(1);
        tst::check(db.userVersion() == 1, "migrateTo(current) is no-op");

        // Unknown target version errors cleanly.
        bool threw = false;
        try
        {
            db.migrateTo(7);
        }
        catch (const mm::store::StoreError&)
        {
            threw = true;
        }
        tst::check(threw, "migrateTo beyond known versions throws");
        tst::check(db.userVersion() == 1, "failed migration left version unchanged");

        // Leave the on-disk file at v0 for the reopen test below.
        db.migrateTo(0);
    }

    // Down then reopen: Store::open must migrate the v0 file back to v1.
    auto reopened = Store::open(tmp.file());
    tst::check(reopened.userVersion() == 1, "reopen re-migrates v0 file to v1");
    tst::check(tableCount(reopened.handle()) > 0, "tables present after reopen migration");

    tst::done("store-migrations");
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL UNCAUGHT: %s\n", e.what());
        ++tst::failures;
    }
    return tst::failures;
}
