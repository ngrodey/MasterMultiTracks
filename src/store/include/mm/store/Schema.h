// Schema v1 DDL + migration framework (MM-T08).
// DDL source of truth: docs/architecture/02-analysis/storage-schema.md — the
// table statements below are VERBATIM from that document (card MM-T08 scope).
// The document's leading "PRAGMA journal_mode=WAL; PRAGMA foreign_keys=ON"
// line is connection-scoped, applied by Store::open(), not inside migrations
// (WAL cannot be entered from within a transaction).
// Addendum (required by MM-T08 card + AM §6): accounting_rows table and
// append-only triggers — flagged to the orchestrator because
// storage-schema.md does not yet carry them (docs/ is outside the STO lane).
#pragma once

namespace mm::store
{
    // Current schema version (PRAGMA user_version).
    inline constexpr int kSchemaVersion = 1;

    // DDL for v0 -> v1, executed as one transaction by the migrator.
    const char* ddlV1Up();

    // v1 -> v0 (test/support only; drops every v1 object).
    const char* ddlV1Down();
} // namespace mm::store
