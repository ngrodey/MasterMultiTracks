// src/release — Album-Level Backup & Restore (includes tracks, artwork, and
// portable SQLite album database containing measurements, spots, acks, tags).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "mm/albummodel/AlbumModel.h"
#include "mm/store/Store.h"

namespace mm::release
{

struct BackupInfo
{
    std::string archivePath;
    std::string albumName;
    std::string timestamp;
    std::int64_t sizeBytes = 0;
};

struct BackupResult
{
    bool ok = false;
    std::string archivePath;
    int trackFilesBackedUp = 0;
    std::string error;
};

struct RestoreResult
{
    bool ok = false;
    std::int64_t albumId = 0;
    std::string restoredDir;
    int trackFilesRestored = 0;
    std::string error;
};

// Creates an album-level backup archive (.mmbackup.zip) containing:
//  - album_database.db (tracks, variants, runs, measurements, series, spots, acks, tags)
//  - tracks/<variant audio files>
//  - artwork/<album cover + track artwork>
//  - backup_manifest.json
// `backupDirOrZipPath` may be a directory (<dir>/<Album>_YYYYMMDD_HHMMSS.mmbackup.zip)
// or an explicit .zip file path.
BackupResult backupAlbumToArchive(const store::Store& store,
                                  const albummodel::AlbumSnapshot& snap,
                                  const std::string& backupDirOrZipPath);

// Extracts an album backup archive into <restoreBaseDir>/<AlbumName_restored>
// and imports the portable database + track audio files into dstStore.
RestoreResult restoreAlbumFromArchive(store::Store& dstStore,
                                      const std::string& archiveZipPath,
                                      const std::string& restoreBaseDir);

// Lists existing album backups inside <storageRoot>/Backups, newest first.
std::vector<BackupInfo> listAlbumBackups(const std::string& storageRoot);

} // namespace mm::release
