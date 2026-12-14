// Store lifecycle + migration framework (MM-T08).
#include "detail.h"
#include "mm/store/Schema.h"

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace mm::store
{
    // ------------------------------------------------------------ raw helpers
    void execSql(sqlite3* db, const char* sql)
    {
        char* err = nullptr;
        if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK)
        {
            const std::string msg = err != nullptr ? err : "sqlite exec failed";
            sqlite3_free(err);
            throw StoreError("sql: " + msg, sqlite3_errcode(db));
        }
    }

    int getUserVersion(sqlite3* db)
    {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db, "PRAGMA user_version;", -1, &stmt, nullptr) != SQLITE_OK)
            throw StoreError("prepare user_version", sqlite3_errcode(db));
        int v = 0;
        if (sqlite3_step(stmt) == SQLITE_ROW)
            v = sqlite3_column_int(stmt, 0);
        sqlite3_finalize(stmt);
        return v;
    }

    void setUserVersion(sqlite3* db, int version)
    {
        // PRAGMA values cannot be bound — version is a compile-time int.
        execSql(db, ("PRAGMA user_version=" + std::to_string(version) + ";").c_str());
    }

    Txn::Txn(sqlite3* db_)
        : db(db_)
    {
        execSql(db, "BEGIN IMMEDIATE;");
    }

    Txn::~Txn()
    {
        if (active)
            sqlite3_exec(db, "ROLLBACK;", nullptr, nullptr, nullptr);
    }

    void Txn::commit()
    {
        execSql(db, "COMMIT;");
        active = false;
    }

    // ------------------------------------------------------------------ Stmt
    Stmt::Stmt(sqlite3* db, const char* sql)
    {
        if (sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr) != SQLITE_OK)
            throw StoreError(std::string("prepare: ") + sqlite3_errmsg(db) + " [" + sql + "]",
                             sqlite3_errcode(db));
    }

    Stmt::~Stmt()
    {
        if (stmt != nullptr)
            sqlite3_finalize(stmt);
    }

    void Stmt::bindText(int idx, const std::string& v)
    {
        sqlite3_bind_text(stmt, idx, v.data(), static_cast<int>(v.size()), SQLITE_TRANSIENT);
    }

    void Stmt::bindOptText(int idx, const std::optional<std::string>& v)
    {
        if (v.has_value())
            bindText(idx, *v);
        else
            sqlite3_bind_null(stmt, idx);
    }

    void Stmt::bindI64(int idx, std::int64_t v)
    {
        sqlite3_bind_int64(stmt, idx, v);
    }

    void Stmt::bindOptI64(int idx, const std::optional<std::int64_t>& v)
    {
        if (v.has_value())
            sqlite3_bind_int64(stmt, idx, *v);
        else
            sqlite3_bind_null(stmt, idx);
    }

    void Stmt::bindReal(int idx, double v)
    {
        sqlite3_bind_double(stmt, idx, v);
    }

    void Stmt::bindOptReal(int idx, const std::optional<double>& v)
    {
        if (v.has_value())
            sqlite3_bind_double(stmt, idx, *v);
        else
            sqlite3_bind_null(stmt, idx);
    }

    void Stmt::bindBlob(int idx, const void* data, int nbytes)
    {
        static const char emptyBlob[1] = {0};
        sqlite3_bind_blob(stmt, idx, data != nullptr ? data : static_cast<const void*>(emptyBlob),
                          nbytes, SQLITE_TRANSIENT);
    }

    int Stmt::step()
    {
        const int rc = sqlite3_step(stmt);
        if (rc != SQLITE_ROW && rc != SQLITE_DONE)
            throw StoreError(std::string("step: ") + sqlite3_errmsg(sqlite3_db_handle(stmt)), rc);
        return rc;
    }

    std::int64_t Stmt::colI64(int i) const
    {
        return sqlite3_column_int64(stmt, i);
    }

    std::string Stmt::colText(int i) const
    {
        const unsigned char* t = sqlite3_column_text(stmt, i);
        if (t == nullptr)
            throw StoreError("unexpected NULL in NOT NULL column");
        return reinterpret_cast<const char*>(t); // NUL-terminated UTF-8
    }

    std::optional<std::int64_t> Stmt::colOptI64(int i) const
    {
        if (sqlite3_column_type(stmt, i) == SQLITE_NULL)
            return std::nullopt;
        return sqlite3_column_int64(stmt, i);
    }

    std::optional<double> Stmt::colOptReal(int i) const
    {
        if (sqlite3_column_type(stmt, i) == SQLITE_NULL)
            return std::nullopt;
        return sqlite3_column_double(stmt, i);
    }

    std::optional<std::string> Stmt::colOptText(int i) const
    {
        if (sqlite3_column_type(stmt, i) == SQLITE_NULL)
            return std::nullopt;
        const unsigned char* t = sqlite3_column_text(stmt, i);
        return std::string(reinterpret_cast<const char*>(t));
    }

    const void* Stmt::colBlob(int i, int& nbytes) const
    {
        nbytes = sqlite3_column_bytes(stmt, i);
        return sqlite3_column_blob(stmt, i);
    }

    bool Stmt::colIsNull(int i) const
    {
        return sqlite3_column_type(stmt, i) == SQLITE_NULL;
    }

    // ------------------------------------------------------------- migrations
    namespace
    {
        struct Migration
        {
            int version;
            const char* up;
            const char* down;
        };

        const std::vector<Migration>& migrations()
        {
            static const std::vector<Migration> table = {
                {1, ddlV1Up(), ddlV1Down()},
            };
            return table;
        }

        const Migration* findMigration(int version)
        {
            for (const auto& m : migrations())
                if (m.version == version)
                    return &m;
            return nullptr;
        }
    } // namespace

    // ------------------------------------------------------------------ Store
    Store Store::open(const std::string& path)
    {
        if (path != ":memory:")
        {
            const std::filesystem::path p(path);
            if (p.has_parent_path() && !p.parent_path().empty())
                std::filesystem::create_directories(p.parent_path());
        }

        auto impl = std::make_unique<Impl>();
        const int rc = sqlite3_open_v2(path.c_str(), &impl->db,
                                       SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE
                                           | SQLITE_OPEN_FULLMUTEX,
                                       nullptr);
        if (rc != SQLITE_OK)
        {
            const std::string msg =
                impl->db != nullptr ? sqlite3_errmsg(impl->db) : "sqlite3_open_v2 failed";
            if (impl->db != nullptr)
                sqlite3_close(impl->db);
            throw StoreError("open " + path + ": " + msg, rc);
        }

        // Connection pragmas (storage-schema.md header line; WAL cannot be
        // entered inside a migration txn, so they belong here).
        try
        {
            execSql(impl->db, "PRAGMA journal_mode=WAL;");
            execSql(impl->db, "PRAGMA foreign_keys=ON;");
            sqlite3_busy_timeout(impl->db, 5000);
        }
        catch (...)
        {
            sqlite3_close(impl->db);
            throw;
        }

        Store store(std::move(impl));
        store.migrateTo(kSchemaVersion);
        return store;
    }

    Store::Store(std::unique_ptr<Impl>&& impl_)
        : impl(std::move(impl_))
    {
    }

    Store::~Store()
    {
        if (impl != nullptr && impl->db != nullptr)
        {
            sqlite3_close(impl->db);
            impl->db = nullptr;
        }
    }

    Store::Store(Store&&) noexcept = default;
    Store& Store::operator=(Store&&) noexcept = default;

    int Store::userVersion() const
    {
        return getUserVersion(impl->db);
    }

    void Store::migrateTo(int targetVersion)
    {
        std::lock_guard lock(impl->writeMtx);
        int cur = getUserVersion(impl->db);
        while (cur < targetVersion)
        {
            const Migration* m = findMigration(cur + 1);
            if (m == nullptr)
                throw StoreError("no migration v" + std::to_string(cur + 1));
            Txn txn(impl->db);
            execSql(impl->db, m->up);
            setUserVersion(impl->db, m->version);
            txn.commit();
            cur = m->version;
        }
        while (cur > targetVersion)
        {
            const Migration* m = findMigration(cur);
            if (m == nullptr)
                throw StoreError("no down-migration for v" + std::to_string(cur));
            Txn txn(impl->db);
            execSql(impl->db, m->down);
            setUserVersion(impl->db, cur - 1);
            txn.commit();
            cur -= 1;
        }
    }

    sqlite3* Store::handle() const
    {
        return impl->db;
    }
} // namespace mm::store
