// src/release — Cloud Storage Sync (Dropbox, Google Drive, Proton Drive,
// Microsoft OneDrive) + Custom Local Documents Storage + Portable Album DB
// export/import for folder sharing.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

#include "mm/albummodel/AlbumModel.h"
#include "mm/store/Store.h"

namespace mm::release
{

enum class CloudProvider : int
{
    none = 0,
    dropbox = 1,
    googleDrive = 2,
    protonDrive = 3,
    oneDrive = 4,
};

struct StorageConfig
{
    std::string localStorageDir; // defaults to <Documents>/MasterMultiTracks
    bool cloudEnabled = false;
    CloudProvider provider = CloudProvider::none;
    std::string cloudFolder;     // local sync root for chosen provider
};

struct AlbumCloudLocation
{
    std::int64_t albumId = 0;
    bool useCustom = false;
    bool cloudEnabled = true;
    CloudProvider provider = CloudProvider::none;
    std::string cloudFolder;
    std::string subfolder;
};

struct EffectiveAlbumStorage
{
    bool isCustom = false;
    bool cloudEnabled = false;
    CloudProvider provider = CloudProvider::none;
    std::string targetFolder;
    std::string storageRoot;
};

struct CloudSyncResult
{
    bool ok = false;
    std::string syncedFolder;
    int tracksCopied = 0;
    int tracksSkipped = 0;
    std::string error;
};

struct CloudImportResult
{
    bool ok = false;
    std::int64_t albumId = 0;
    std::string albumName;
    std::string error;
};

std::string cloudProviderKey(CloudProvider p);
std::string cloudProviderDisplayName(CloudProvider p);
CloudProvider cloudProviderFromKey(const std::string& key);

// Default local root in the user's Documents folder (<Documents>/MasterMultiTracks).
std::string defaultDocumentsStorageDir();

// Cross-platform auto-detection of local sync roots for Dropbox, Google Drive,
// Proton Drive, and Microsoft OneDrive. Returns empty string if not detected.
std::string detectCloudProviderFolder(CloudProvider p);

StorageConfig loadStorageConfig(const store::Store& store);
void saveStorageConfig(store::Store& store, const StorageConfig& cfg);

// Active storage root: <cloudFolder>/MasterMultiTracks when cloudEnabled and
// cloudFolder is non-empty, otherwise localStorageDir (default Documents dir).
std::string effectiveStorageRoot(const StorageConfig& cfg);

// Per-album cloud/local storage override (persisted in SQLite settings table).
std::string albumCloudSettingKey(std::int64_t albumId);
AlbumCloudLocation loadAlbumCloudLocation(const store::Store& store, std::int64_t albumId);
void saveAlbumCloudLocation(store::Store& store, const AlbumCloudLocation& loc);
void clearAlbumCloudLocation(store::Store& store, std::int64_t albumId);
EffectiveAlbumStorage resolveAlbumStorage(const StorageConfig& globalCfg,
                                          const AlbumCloudLocation& albumLoc,
                                          std::int64_t albumId,
                                          const std::string& albumName);

// Portable single-album SQLite export & import (shared by Cloud Sync and
// Album Backup/Restore so shared folders & backups carry full track analysis,
// spots, acks, suggestions, tags, and artwork references).
bool exportPortableAlbumDb(const store::Store& srcStore,
                           std::int64_t albumId,
                           const std::string& dstDbPath,
                           const std::unordered_map<std::int64_t, std::string>& variantRelPaths,
                           const std::unordered_map<std::string, std::string>& artworkRelPaths,
                           std::string* errorOut = nullptr);

std::int64_t importPortableAlbumDb(store::Store& dstStore,
                                   const std::string& srcDbPath,
                                   const std::string& extractedBaseDir,
                                   std::string* errorOut = nullptr);

// Syncs the current album (audio tracks + artwork + portable album_database.db)
// into the album's custom folder or <cloudFolder>/MasterMultiTracks/SharedAlbums/<AlbumName>/.
CloudSyncResult syncAlbumToCloud(const store::Store& store,
                                 const albummodel::AlbumSnapshot& snap,
                                 const StorageConfig& cfg);

CloudSyncResult syncAlbumToCloud(const store::Store& store,
                                 const albummodel::AlbumSnapshot& snap,
                                 const StorageConfig& globalCfg,
                                 const AlbumCloudLocation& albumLoc);

// Imports a shared cloud album folder (containing album_database.db + tracks/)
// into dstStore for another collaborator or device.
CloudImportResult importSharedCloudAlbum(store::Store& dstStore,
                                         const std::string& sharedAlbumFolder);

} // namespace mm::release
