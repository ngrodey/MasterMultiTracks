// Internal helpers shared by store.cpp / repositories.cpp (MM-T08).
// Not a public header — lives under src/, not include/.
#pragma once

#include "mm/store/Store.h"

#include <sqlite3.h>

#include <mutex>
#include <optional>
#include <string>

namespace mm::store
{
    struct Store::Impl
    {
        sqlite3* db = nullptr;
        // Single-writer discipline: every mutation serialises here.
        std::mutex writeMtx;
    };

    void execSql(sqlite3* db, const char* sql); // throws StoreError
    int getUserVersion(sqlite3* db);
    void setUserVersion(sqlite3* db, int version); // must run inside txn

    // BEGIN IMMEDIATE (single-writer: grab the write lock up front);
    // rollback on destruction unless commit() was called.
    class Txn
    {
    public:
        explicit Txn(sqlite3* db);
        ~Txn();
        Txn(const Txn&) = delete;
        Txn& operator=(const Txn&) = delete;
        void commit();

    private:
        sqlite3* db;
        bool active = true;
    };

    // RAII prepared statement with typed bind/column helpers. NULL params
    // bind explicitly; text binds are TRANSIENT (strings may die before step).
    class Stmt
    {
    public:
        Stmt(sqlite3* db, const char* sql);
        ~Stmt();
        Stmt(const Stmt&) = delete;
        Stmt& operator=(const Stmt&) = delete;

        void bindText(int idx, const std::string& v);
        void bindOptText(int idx, const std::optional<std::string>& v);
        void bindI64(int idx, std::int64_t v);
        void bindOptI64(int idx, const std::optional<std::int64_t>& v);
        void bindReal(int idx, double v);
        void bindOptReal(int idx, const std::optional<double>& v);
        void bindBlob(int idx, const void* data, int nbytes); // TRANSIENT

        int step(); // SQLITE_ROW / SQLITE_DONE; anything else throws

        std::int64_t colI64(int i) const;
        std::string colText(int i) const; // throws on NULL
        std::optional<std::int64_t> colOptI64(int i) const;
        std::optional<double> colOptReal(int i) const;
        std::optional<std::string> colOptText(int i) const;
        const void* colBlob(int i, int& nbytes) const; // NULL -> {nullptr,0}
        bool colIsNull(int i) const;

        sqlite3_stmt* raw() const { return stmt; }

    private:
        sqlite3_stmt* stmt = nullptr;
    };

    // Row readers — call after a successful step(); column order must match
    // the SELECT in repositories.cpp ("SELECT <cols> FROM ..." constants).
    AlbumRow readAlbum(Stmt& s);
    TrackRow readTrack(Stmt& s);
    VariantRow readVariant(Stmt& s);
    RunRow readRun(Stmt& s);
    MeasurementRow readMeasurement(Stmt& s);
    SpotRow readSpot(Stmt& s);
    AckRow readAck(Stmt& s);
    SuggestionRow readSuggestion(Stmt& s);
    AccountingRow readAccounting(Stmt& s);
} // namespace mm::store
