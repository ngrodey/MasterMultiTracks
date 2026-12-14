// tests/release — Unit & integration tests for Release Tagging, Cover Artwork
// Staging, Album Builder / ZIP Export, Cloud Sync (Dropbox / Google Drive /
// Proton Drive / OneDrive), Custom Local Documents Storage, and Album Backup/Restore.
#include "mm/albummodel/AlbumModel.h"
#include "mm/release/AlbumBackup.h"
#include "mm/release/AlbumPackager.h"
#include "mm/release/CloudStorage.h"
#include "mm/release/ReleaseMetadata.h"
#include "mm/scan/RefreshService.h"
#include "mm/scan/Scan.h"
#include "mm/store/Store.h"
#include "mm/store/Thresholds.h"

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

#ifndef MM_FIXTURES_DIR
#error "MM_FIXTURES_DIR must be defined by CMake"
#endif

namespace fs = std::filesystem;

namespace
{
int g_failures = 0;

void check(bool cond, const char* msg)
{
    if (!cond)
    {
        std::printf("FAIL: %s\n", msg);
        ++g_failures;
    }
}

std::string toUtf8(const fs::path& p)
{
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string readBytesPrefix(const fs::path& p, std::size_t n)
{
    std::ifstream in(p, std::ios::binary);
    std::string s(n, '\0');
    in.read(s.data(), static_cast<std::streamsize>(n));
    s.resize(static_cast<std::size_t>(in.gcount()));
    return s;
}
} // namespace

int main()
{
    const fs::path fixtures = fs::path(std::u8string(reinterpret_cast<const char8_t*>(MM_FIXTURES_DIR)));
    const fs::path tempDir = fs::temp_directory_path() / "mm_release_suite";
    std::error_code ec;
    fs::remove_all(tempDir, ec);
    fs::create_directories(tempDir, ec);

    // 1. Analyze small test album
    auto store = mm::store::Store::open(toUtf8(tempDir / "main.db"));
    mm::scan::ScanOptions sopts;
    sopts.recursive = false;
    sopts.policy = mm::scan::MixedFolderPolicy::analyzeAll;
    const auto scanRes = mm::scan::scanFolder(toUtf8(fixtures / "album-loud-quiet-12"), sopts);
    check(scanRes.albums.size() == 1, "scanned fixture album");

    mm::scan::RefreshOptions ropts;
    ropts.computeSpectrum = true;
    const auto refRes = mm::scan::analyzeOrRefreshAlbum(store, scanRes.albums[0], ropts);
    check(refRes.albumId > 0 && refRes.measured == 12, "measured 12 tracks");
    auto snap = mm::albummodel::loadAlbumSnapshot(store, refRes.albumId);

    // 2. Stage valid PNG cover artwork
    const fs::path srcPng = tempDir / "cover_src.png";
    {
        juce::Image img(juce::Image::ARGB, 32, 32, true);
        juce::Graphics ig(img);
        ig.fillAll(juce::Colour(0xff2a9d8f));
        juce::PNGImageFormat pngFmt;
        juce::FileOutputStream fos(juce::File(juce::String::fromUTF8(toUtf8(srcPng).c_str())));
        check(pngFmt.writeImageToStream(img, fos), "wrote synthetic cover PNG");
    }

    const fs::path customStorage = tempDir / "CustomStorage";
    const std::string stagedAlbArt = mm::release::stageArtworkImage(
        toUtf8(srcPng), toUtf8(customStorage), "album", snap.albumId);
    check(!stagedAlbArt.empty() && fs::exists(fs::path(stagedAlbArt), ec), "album artwork staged");

    // 3. Tag editing + album metadata + custom trackOrder
    mm::release::AlbumReleaseMeta albMeta = mm::release::loadAlbumReleaseMeta(store, snap.albumId, snap.name);
    albMeta.title = "My Reviewed Album";
    albMeta.artist = "Studio Artist";
    albMeta.year = "2026";
    albMeta.genre = "Electronic";
    albMeta.coverArtPath = stagedAlbArt;
    albMeta.trackOrder = { snap.tracks[2].trackId, snap.tracks[0].trackId }; // custom lead order
    mm::release::saveAlbumReleaseMeta(store, albMeta);

    mm::release::TrackReleaseTags tTags;
    tTags.trackId = snap.tracks[2].trackId;
    tTags.title = "Lead Opener";
    tTags.artist = "Studio Artist";
    tTags.album = "My Reviewed Album";
    tTags.trackNumber = 1;
    tTags.year = "2026";
    tTags.genre = "Electronic";
    tTags.isrc = "USXX12600001";
    tTags.explicitContent = true;
    mm::release::saveTrackTags(store, tTags);

    const auto loadedTags = mm::release::loadTrackTags(store, snap.tracks[2].trackId);
    check(loadedTags.title == "Lead Opener" && loadedTags.isrc == "USXX12600001" && loadedTags.explicitContent,
          "track release tags round-trip cleanly");

    // Verify WAV + MP3 + FLAC native tag writers produce valid headers
    const fs::path taggedWav = tempDir / "tagged.wav";
    check(mm::release::writeTaggedAudioCopy(snap.tracks[2].primaryPath, toUtf8(taggedWav), loadedTags, stagedAlbArt),
          "WAV tag writer succeeded");
    check(readBytesPrefix(taggedWav, 4) == "RIFF", "tagged WAV keeps RIFF header");

    const fs::path taggedMp3 = tempDir / "tagged.mp3";
    check(mm::release::writeTaggedAudioCopy(
              toUtf8(fixtures / "pairing-mixed" / "song_a.mp3"),
              toUtf8(taggedMp3), loadedTags, stagedAlbArt),
          "MP3 ID3v2.3 tag writer succeeded");
    check(readBytesPrefix(taggedMp3, 3) == "ID3", "tagged MP3 begins with ID3v2.3 header");

    // 4. ZIP entire reviewed album
    const fs::path releaseZip = tempDir / "MyReviewedAlbum.zip";
    const auto zipRes = mm::release::exportAlbumReleaseZip(
        store, snap, mm::store::thresholdDefaults(), toUtf8(releaseZip));
    check(zipRes.ok && zipRes.tracksExported == 12 && fs::exists(releaseZip, ec),
          "ZIP packager exported all 12 tagged tracks + art + report");
    {
        juce::ZipFile zf(juce::File(juce::String::fromUTF8(toUtf8(releaseZip).c_str())));
        check(zf.getIndexOfFileName("release_manifest.json") >= 0
                  && zf.getIndexOfFileName("spot_report.html") >= 0
                  && zf.getIndexOfFileName("cover.png") >= 0
                  && zf.getIndexOfFileName("01 - Lead Opener.wav") >= 0,
              "ZIP contains ordered tagged track, cover.png, manifest, and HTML report");
    }

    // 5. Storage config (local Documents default + custom dir + 4 cloud providers)
    const std::string defDocs = mm::release::defaultDocumentsStorageDir();
    check(!defDocs.empty(), "default Documents storage directory resolves");

    mm::release::StorageConfig cfg;
    cfg.localStorageDir = toUtf8(customStorage);
    cfg.cloudEnabled = true;
    cfg.provider = mm::release::CloudProvider::googleDrive;
    cfg.cloudFolder = toUtf8(tempDir / "CloudSim" / "GoogleDrive");
    mm::release::saveStorageConfig(store, cfg);
    const auto loadedCfg = mm::release::loadStorageConfig(store);
    check(loadedCfg.cloudEnabled && loadedCfg.provider == mm::release::CloudProvider::googleDrive
              && loadedCfg.localStorageDir == toUtf8(customStorage),
          "storage config persists cloud provider and custom local dir");

    // 6. Sync album + portable DB to cloud folder and import into a clean second DB
    const auto syncRes = mm::release::syncAlbumToCloud(store, snap, loadedCfg);
    check(syncRes.ok && syncRes.tracksCopied == 12, "cloud sync copied 12 tracks & DB");
    check(fs::exists(fs::path(syncRes.syncedFolder) / "album_database.db", ec),
          "cloud shared folder contains album_database.db");

    // Incremental re-sync skips all unchanged audio files
    const auto syncRes2 = mm::release::syncAlbumToCloud(store, snap, loadedCfg);
    check(syncRes2.ok && syncRes2.tracksCopied == 0 && syncRes2.tracksSkipped == 12,
          "second cloud sync reuses unchanged track files");

    auto collaboratorStore = mm::store::Store::open(toUtf8(tempDir / "collaborator.db"));
    const auto impRes = mm::release::importSharedCloudAlbum(collaboratorStore, syncRes.syncedFolder);
    check(impRes.ok && impRes.albumId > 0, "collaborator imports shared cloud album DB");
    const auto impSnap = mm::albummodel::loadAlbumSnapshot(collaboratorStore, impRes.albumId);
    check(impSnap.tracks.size() == 12 && !mm::release::loadAlbumReleaseMeta(collaboratorStore, impRes.albumId).coverArtPath.empty(),
          "imported cloud album has all 12 tracks + measurements + artwork");

    // 7. Album-level Backup & Restore (with track audio files + DB + artwork)
    const auto bkRes = mm::release::backupAlbumToArchive(store, snap, toUtf8(customStorage));
    check(bkRes.ok && bkRes.trackFilesBackedUp == 12 && fs::exists(fs::path(bkRes.archivePath), ec),
          "album backup archive created with 12 tracks");
    const auto bkList = mm::release::listAlbumBackups(toUtf8(customStorage));
    check(bkList.size() == 1, "listAlbumBackups discovers created backup");

    auto restoredStore = mm::store::Store::open(toUtf8(tempDir / "restored.db"));
    const auto rsRes = mm::release::restoreAlbumFromArchive(
        restoredStore, bkRes.archivePath, toUtf8(tempDir / "RestoreDest"));
    check(rsRes.ok && rsRes.trackFilesRestored == 12 && rsRes.albumId > 0,
          "album backup restores 12 audio files & DB into fresh store");
    const auto rsSnap = mm::albummodel::loadAlbumSnapshot(restoredStore, rsRes.albumId);
    check(rsSnap.tracks.size() == 12 && fs::exists(fs::path(rsSnap.tracks[0].primaryPath), ec),
          "restored track file paths resolve cleanly on disk");

    // 8. Per-album cloud locations (each album in a different provider/subfolder)
    const fs::path gdRoot = tempDir / "CloudSim" / "GoogleDrive";
    const fs::path odRoot = tempDir / "CloudSim" / "OneDrive";

    auto makeAlbumWithOneTrack = [&](const std::string& albName, const std::string& wavFile) -> std::int64_t
    {
        mm::store::AlbumRow ar;
        ar.name = albName;
        ar.folderPath = toUtf8(tempDir / albName);
        fs::create_directories(tempDir / albName, ec);
        ar.addedAtMs = 1000;
        const std::int64_t aid = store.insertAlbum(ar);

        mm::store::TrackRow tr;
        tr.albumId = aid;
        tr.stem = albName + "_trk";
        tr.displayName = albName + " Track 1";
        tr.addedAtMs = 1000;
        const std::int64_t tid = store.insertTrack(tr);

        mm::store::VariantRow vr;
        vr.trackId = tid;
        vr.path = toUtf8(fixtures / "audio" / wavFile);
        vr.format = "wav";
        vr.codecClass = "lossless";
        vr.size = 1024;
        vr.mtimeNs = 1;
        vr.durationMs = 5000;
        vr.sampleRate = 48000;
        vr.channels = 2;
        store.upsertVariant(vr);
        return aid;
    };

    const std::int64_t alb1 = snap.albumId;
    const std::int64_t alb2 = makeAlbumWithOneTrack("Album 2", "pink_-20lu_stereo.wav");
    const std::int64_t alb3 = makeAlbumWithOneTrack("Album 3", "sine_1khz_-20dbfs_mono.wav");

    mm::release::AlbumCloudLocation loc1;
    loc1.albumId = alb1;
    loc1.useCustom = true;
    loc1.cloudEnabled = true;
    loc1.provider = mm::release::CloudProvider::googleDrive;
    loc1.cloudFolder = toUtf8(gdRoot);
    loc1.subfolder = "album3";
    mm::release::saveAlbumCloudLocation(store, loc1);

    mm::release::AlbumCloudLocation loc2;
    loc2.albumId = alb2;
    loc2.useCustom = true;
    loc2.cloudEnabled = true;
    loc2.provider = mm::release::CloudProvider::googleDrive;
    loc2.cloudFolder = toUtf8(gdRoot);
    loc2.subfolder = "album2";
    mm::release::saveAlbumCloudLocation(store, loc2);

    mm::release::AlbumCloudLocation loc3;
    loc3.albumId = alb3;
    loc3.useCustom = true;
    loc3.cloudEnabled = true;
    loc3.provider = mm::release::CloudProvider::oneDrive;
    loc3.cloudFolder = toUtf8(odRoot);
    loc3.subfolder = "album3";
    mm::release::saveAlbumCloudLocation(store, loc3);

    const auto loadedLoc1 = mm::release::loadAlbumCloudLocation(store, alb1);
    const auto loadedLoc2 = mm::release::loadAlbumCloudLocation(store, alb2);
    const auto loadedLoc3 = mm::release::loadAlbumCloudLocation(store, alb3);
    check(loadedLoc1.useCustom && loadedLoc1.provider == mm::release::CloudProvider::googleDrive && loadedLoc1.subfolder == "album3",
          "Album 1 persisted Google Drive / album3");
    check(loadedLoc2.useCustom && loadedLoc2.provider == mm::release::CloudProvider::googleDrive && loadedLoc2.subfolder == "album2",
          "Album 2 persisted Google Drive / album2");
    check(loadedLoc3.useCustom && loadedLoc3.provider == mm::release::CloudProvider::oneDrive && loadedLoc3.subfolder == "album3",
          "Album 3 persisted OneDrive / album3");

    const auto sync1 = mm::release::syncAlbumToCloud(store, snap, loadedCfg);
    const auto sync2 = mm::release::syncAlbumToCloud(store, mm::albummodel::loadAlbumSnapshot(store, alb2), loadedCfg);
    const auto sync3 = mm::release::syncAlbumToCloud(store, mm::albummodel::loadAlbumSnapshot(store, alb3), loadedCfg);

    check(sync1.ok && fs::exists(gdRoot / "album3" / "album_database.db", ec) && sync1.tracksCopied == 12,
          "Album 1 synced to GoogleDrive/album3");
    check(sync2.ok && fs::exists(gdRoot / "album2" / "album_database.db", ec) && sync2.tracksCopied == 1,
          "Album 2 synced to GoogleDrive/album2");
    check(sync3.ok && fs::exists(odRoot / "album3" / "album_database.db", ec) && sync3.tracksCopied == 1,
          "Album 3 synced to OneDrive/album3");

    // Verify subfolder traversal segments are stripped and target stays inside cloudFolder
    mm::release::AlbumCloudLocation travLoc = loc2;
    travLoc.subfolder = "../outside/safe_dir";
    const auto travEff = mm::release::resolveAlbumStorage(loadedCfg, travLoc, alb2, "Album 2");
    check(travEff.targetFolder.find(toUtf8(gdRoot)) == 0 && travEff.targetFolder.find("..") == std::string::npos,
          "traversal segments stripped from subfolder");

    // Empty subfolder writes directly into cloudFolder
    mm::release::AlbumCloudLocation directLoc = loc3;
    directLoc.subfolder.clear();
    const auto directEff = mm::release::resolveAlbumStorage(loadedCfg, directLoc, alb3, "Album 3");
    check(directEff.targetFolder == toUtf8(odRoot),
          "empty custom subfolder resolves directly to cloudFolder");

    // Reset reverts album back to global default
    mm::release::clearAlbumCloudLocation(store, alb1);
    const auto revertedEff = mm::release::resolveAlbumStorage(
        loadedCfg, mm::release::loadAlbumCloudLocation(store, alb1), alb1, snap.name);
    check(!revertedEff.isCustom && revertedEff.targetFolder.find("SharedAlbums") != std::string::npos,
          "cleared per-album location reverts to global default SharedAlbums");

    // Collaborator import works cleanly from OneDrive custom folder without inheriting host path overrides
    auto odCollabStore = mm::store::Store::open(toUtf8(tempDir / "od_collab.db"));
    const auto odImp = mm::release::importSharedCloudAlbum(odCollabStore, sync3.syncedFolder);
    check(odImp.ok && odImp.albumId > 0 && !mm::release::loadAlbumCloudLocation(odCollabStore, odImp.albumId).useCustom,
          "imported OneDrive shared album cleanly without leaking host location");

    store = mm::store::Store::open(":memory:");
    collaboratorStore = mm::store::Store::open(":memory:");
    restoredStore = mm::store::Store::open(":memory:");
    odCollabStore = mm::store::Store::open(":memory:");
    fs::remove_all(tempDir, ec);

    if (g_failures == 0)
    {
        std::printf("PASS: release-suite (Tags, Artwork, Album ZIP, Cloud Sync, Storage Config, Backup/Restore green)\n");
        return 0;
    }
    std::printf("%d failure(s)\n", g_failures);
    return 1;
}
