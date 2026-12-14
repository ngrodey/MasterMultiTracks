// Vendored SQLite smoke (STO lane scaffold test, label "unit").
// Exit code == number of failed checks.
#include <cstdio>
#include <sqlite3.h>

namespace
{
    int failures = 0;

    void check(bool ok, const char* what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++failures;
        }
    }
} // namespace

int main()
{
    sqlite3* db = nullptr;
    check(sqlite3_open(":memory:", &db) == SQLITE_OK, "open :memory:");

    if (db != nullptr)
    {
        char* err = nullptr;
        check(sqlite3_exec(db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, &err) == SQLITE_OK,
              "WAL pragma");
        check(sqlite3_exec(db, "CREATE TABLE runs (id INTEGER PRIMARY KEY, started_at TEXT);",
                           nullptr, nullptr,
                           &err) == SQLITE_OK,
              "create table");
        check(sqlite3_exec(db, "INSERT INTO runs (started_at) VALUES ('2026-12-03T00:00:00Z');",
                           nullptr, nullptr,
                           &err) == SQLITE_OK,
              "insert");

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db, "SELECT COUNT(*) FROM runs;", -1, &stmt, nullptr) == SQLITE_OK)
        {
            check(sqlite3_step(stmt) == SQLITE_ROW, "select row");
            check(sqlite3_column_int(stmt, 0) == 1, "count == 1");
            sqlite3_finalize(stmt);
        }
        else
        {
            check(false, "prepare select");
        }
        sqlite3_close(db);
    }

    std::printf("store-sqlite-smoke: %d failure(s) (sqlite %s)\n",
                failures, sqlite3_libversion());
    return failures;
}
