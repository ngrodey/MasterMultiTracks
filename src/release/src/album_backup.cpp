// src/release — Album-Level Backup & Restore implementation.
#include "mm/release/AlbumBackup.h"

#include "mm/release/CloudStorage.h"
#include "mm/release/ReleaseMetadata.h"

#include <algorithm>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <unordered_map>

#include <juce_core/juce_core.h>

namespace mm::release
{
namespace
{
namespace fs = std::filesystem;

fs::path utf8Path(const std::string& p)
{
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(p.data()), p.size()));
}

std::string pathToUtf8(const fs::path& p)
{
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string timestampStamp()
{
    const auto now = std::time(nullptr);
    std::tm tmVal{};
#if defined(_WIN32)
    localtime_s(&tmVal, &now);
#else
    localtime_r(&now, &tmVal);
#endif
    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y%m%d_%H%M%S", &tmVal);
    return buf;
}
} // namespace

BackupResult backupAlbumToArchive(const store::Store& store,
                                  const albummodel::AlbumSnapshot& snap,
                                  const std::string& backupDirOrZipPath)
{
    BackupResult res;
    if (snap.albumId <= 0)
    {
        res.error = "Open an album before creating a backup.";
        return res;
    }

    std::error_code ec;
    const fs::path targetArg = utf8Path(backupDirOrZipPath);
    std::string archivePathStr;
    if (targetArg.extension() == ".zip")
    {
        fs::create_directories(targetArg.parent_path(), ec);
        archivePathStr = pathToUtf8(targetArg);
    }
    else
    {
        const fs::path backupDir = targetArg / "Backups";
        fs::create_directories(backupDir, ec);
        const std::string safeName = sanitizeFilename(snap.name, "Album_" + std::to_string(snap.albumId));
        const fs::path archiveP = backupDir / utf8Path(safeName + "_" + timestampStamp() + ".mmbackup.zip");
        archivePathStr = pathToUtf8(archiveP);
    }
    res.archivePath = archivePathStr;

    const fs::path tempDir = fs::temp_directory_path()
                             / ("mm_backup_stage_" + std::to_string(snap.albumId) + "_"
                                + std::to_string(juce::Time::currentTimeMillis()));
    fs::remove_all(tempDir, ec);
    fs::create_directories(tempDir, ec);

    juce::ZipFile::Builder builder;
    std::unordered_map<std::int64_t, std::string> variantRelPaths;

    for (const auto& tv : snap.tracks)
    {
        for (const auto& vr : store.variantsForTrack(tv.trackId))
        {
            const fs::path srcP = utf8Path(vr.path);
            if (!fs::is_regular_file(srcP, ec))
                continue;
            const std::string rel = "tracks/" + std::to_string(vr.id) + "_" + srcP.filename().string();
            const std::string ext = srcP.extension().string();
            const bool compressedExt = (ext == ".mp3" || ext == ".flac" || ext == ".MP3" || ext == ".FLAC");
            builder.addFile(juce::File(juce::String::fromUTF8(vr.path.c_str())),
                            compressedExt ? 0 : 4,
                            juce::String::fromUTF8(rel.c_str()));
            variantRelPaths[vr.id] = rel;
            ++res.trackFilesBackedUp;
        }
    }

    std::unordered_map<std::string, std::string> artRelPaths;
    auto stageArt = [&](const std::string& artPath, const std::string& tag)
    {
        if (artPath.empty() || artRelPaths.count(artPath))
            return;
        const fs::path ap = utf8Path(artPath);
        if (!fs::is_regular_file(ap, ec))
            return;
        const std::string rel = "artwork/" + tag + ap.extension().string();
        builder.addFile(juce::File(juce::String::fromUTF8(artPath.c_str())),
                        4, juce::String::fromUTF8(rel.c_str()));
        artRelPaths[artPath] = rel;
    };

    const AlbumReleaseMeta aMeta = loadAlbumReleaseMeta(store, snap.albumId, snap.name);
    stageArt(aMeta.coverArtPath, "album_cover");
    for (const auto& tv : snap.tracks)
    {
        const TrackReleaseTags tTags = loadTrackTags(store, tv.trackId, tv.displayName);
        stageArt(tTags.artworkPath, "track_" + std::to_string(tv.trackId));
    }

    const fs::path portableDb = tempDir / "album_database.db";
    std::string dbErr;
    if (!exportPortableAlbumDb(store, snap.albumId, pathToUtf8(portableDb), variantRelPaths, artRelPaths, &dbErr))
    {
        fs::remove_all(tempDir, ec);
        res.error = "Failed building backup database: " + dbErr;
        return res;
    }
    builder.addFile(juce::File(juce::String::fromUTF8(pathToUtf8(portableDb).c_str())),
                    6, "album_database.db");

    const fs::path manifestP = tempDir / "backup_manifest.json";
    {
        auto obj = std::make_unique<juce::DynamicObject>();
        obj->setProperty("albumName", juce::String::fromUTF8(snap.name.c_str()));
        obj->setProperty("timestamp", juce::String::fromUTF8(timestampStamp().c_str()));
        obj->setProperty("trackCount", static_cast<int>(snap.tracks.size()));
        obj->setProperty("trackFiles", res.trackFilesBackedUp);
        std::ofstream mf(manifestP, std::ios::binary | std::ios::trunc);
        mf << juce::JSON::toString(juce::var(obj.release()), false).toStdString();
    }
    builder.addFile(juce::File(juce::String::fromUTF8(pathToUtf8(manifestP).c_str())),
                    6, "backup_manifest.json");

    const juce::File outZip(juce::String::fromUTF8(archivePathStr.c_str()));
    outZip.getParentDirectory().createDirectory();
    const juce::File tmpZip = outZip.getSiblingFile(outZip.getFileName() + ".tmp");
    tmpZip.deleteFile();
    {
        juce::FileOutputStream fos(tmpZip);
        if (!fos.openedOk() || !builder.writeToStream(fos, nullptr))
        {
            tmpZip.deleteFile();
            fs::remove_all(tempDir, ec);
            res.error = "Failed writing album backup ZIP archive.";
            return res;
        }
        fos.flush();
    }
    if (!tmpZip.moveFileTo(outZip))
    {
        tmpZip.deleteFile();
        fs::remove_all(tempDir, ec);
        res.error = "Failed finalizing backup archive.";
        return res;
    }

    fs::remove_all(tempDir, ec);
    res.ok = true;
    return res;
}

RestoreResult restoreAlbumFromArchive(store::Store& dstStore,
                                      const std::string& archiveZipPath,
                                      const std::string& restoreBaseDir)
{
    RestoreResult res;
    const juce::File zipFileObj(juce::String::fromUTF8(archiveZipPath.c_str()));
    if (!zipFileObj.existsAsFile())
    {
        res.error = "Backup archive file does not exist.";
        return res;
    }

    juce::ZipFile zip(zipFileObj);
    if (zip.getNumEntries() <= 0 || zip.getIndexOfFileName("album_database.db") < 0)
    {
        res.error = "Archive is not a valid MasterMultiTracks album backup (missing album_database.db).";
        return res;
    }

    const std::string stem = sanitizeFilename(zipFileObj.getFileNameWithoutExtension().toStdString(), "RestoredAlbum");
    const fs::path restoreDir = utf8Path(restoreBaseDir) / "Restored"
                                / utf8Path(stem + "_" + std::to_string(juce::Time::currentTimeMillis()));
    std::error_code ec;
    fs::create_directories(restoreDir, ec);

    const auto uncompRes = zip.uncompressTo(juce::File(juce::String::fromUTF8(pathToUtf8(restoreDir).c_str())), true);
    if (uncompRes.failed())
    {
        res.error = "Failed extracting backup archive: " + uncompRes.getErrorMessage().toStdString();
        return res;
    }

    // Count restored audio files under tracks/
    const fs::path tracksDir = restoreDir / "tracks";
    if (fs::is_directory(tracksDir, ec))
    {
        for (const auto& entry : fs::directory_iterator(tracksDir, ec))
            if (entry.is_regular_file(ec))
                ++res.trackFilesRestored;
    }

    const fs::path portableDb = restoreDir / "album_database.db";
    std::string impErr;
    const std::int64_t newAlbumId = importPortableAlbumDb(dstStore, pathToUtf8(portableDb), pathToUtf8(restoreDir), &impErr);
    if (newAlbumId <= 0)
    {
        res.error = impErr.empty() ? "Failed importing restored album database." : impErr;
        return res;
    }

    res.ok = true;
    res.albumId = newAlbumId;
    res.restoredDir = pathToUtf8(restoreDir);
    return res;
}

std::vector<BackupInfo> listAlbumBackups(const std::string& storageRoot)
{
    std::vector<BackupInfo> out;
    const fs::path backupDir = utf8Path(storageRoot) / "Backups";
    std::error_code ec;
    if (!fs::is_directory(backupDir, ec))
        return out;

    for (const auto& entry : fs::directory_iterator(backupDir, ec))
    {
        if (!entry.is_regular_file(ec)) continue;
        const std::string fname = entry.path().filename().string();
        if (fname.size() < 4 || fname.substr(fname.size() - 4) != ".zip")
            continue;
        BackupInfo bi;
        bi.archivePath = pathToUtf8(entry.path());
        bi.albumName = entry.path().stem().string();
        bi.sizeBytes = static_cast<std::int64_t>(fs::file_size(entry.path(), ec));
        // Trim trailing .mmbackup and timestamp if present
        if (bi.albumName.size() > 9 && bi.albumName.substr(bi.albumName.size() - 9) == ".mmbackup")
            bi.albumName = bi.albumName.substr(0, bi.albumName.size() - 9);
        if (bi.albumName.size() > 16 && bi.albumName[bi.albumName.size() - 16] == '_')
        {
            bi.timestamp = bi.albumName.substr(bi.albumName.size() - 15);
            bi.albumName = bi.albumName.substr(0, bi.albumName.size() - 16);
        }
        out.push_back(std::move(bi));
    }

    std::sort(out.begin(), out.end(), [](const BackupInfo& a, const BackupInfo& b)
    {
        return a.archivePath > b.archivePath;
    });
    return out;
}

} // namespace mm::release
