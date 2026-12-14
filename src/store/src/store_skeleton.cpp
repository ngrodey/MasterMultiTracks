// src/store skeleton (MM-T01). Schema v1 DDL + DAO + migrations arrive in
// MM-T08 against docs/architecture/02-analysis/storage-schema.md (STO-only).
#include <sqlite3.h>

namespace mm::store
{
    int storeSkeletonProbe()
    {
        // Proves the vendored amalgamation links; real single-writer WAL setup
        // arrives with T08.
        return sqlite3_libversion_number() > 3045000 ? 0 : 1;
    }
} // namespace mm::store
