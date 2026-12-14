// src/release — Cloud Storage Sync & Portable Single-Album DB implementation.
#include "mm/release/CloudStorage.h"

#include "mm/release/ReleaseMetadata.h"

#include <algorithm>
#include <cstdlib>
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

std::string envVar(const char* name)
{
    const auto v = juce::SystemStats::getEnvironmentVariable(name, {});
    return v.toStdString();
}

std::string refSettingKey(std::int64_t albumId)
{
    return "album_refs_" + std::to_string(albumId);
}

std::string remapArtworkPath(const std::string& orig,
                             const std::unordered_map<std::string, std::string>& map,
                             const fs::path& baseDir)
{
    if (orig.empty())
        return {};
    if (const auto it = map.find(orig); it != map.end())
        return it->second;
    if (!baseDir.empty())
    {
        const fs::path candidate = baseDir / utf8Path(orig);
        std::error_code ec;
        if (fs::exists(candidate, ec))
            return pathToUtf8(candidate);
    }
    return orig;
}

fs::path sanitizeRelativeSubfolder(const std::string& raw)
{
    fs::path rel;
    std::size_t start = 0;
    while (start < raw.size())
    {
        std::size_t end = raw.find_first_of("/\\", start);
        if (end == std::string::npos)
            end = raw.size();
        const std::string seg = raw.substr(start, end - start);
        start = end + 1;
        if (seg.empty() || seg == "." || seg == "..")
            continue;
        // Strip leading/trailing whitespace and colons on drive-like fragments
        std::string cleaned = sanitizeFilename(seg, {});
        if (cleaned.empty() || cleaned == "." || cleaned == "..")
            continue;
        rel /= utf8Path(cleaned);
    }
    return rel;
}
} // namespace

std::string cloudProviderKey(CloudProvider p)
{
    switch (p)
    {
        case CloudProvider::dropbox:     return "dropbox";
        case CloudProvider::googleDrive: return "google_drive";
        case CloudProvider::protonDrive: return "proton_drive";
        case CloudProvider::oneDrive:    return "onedrive";
        default:                         return "none";
    }
}

std::string cloudProviderDisplayName(CloudProvider p)
{
    switch (p)
    {
        case CloudProvider::dropbox:     return "Dropbox";
        case CloudProvider::googleDrive: return "Google Drive";
        case CloudProvider::protonDrive: return "Proton Drive";
        case CloudProvider::oneDrive:    return "Microsoft OneDrive";
        default:                         return "Local Only";
    }
}

CloudProvider cloudProviderFromKey(const std::string& key)
{
    if (key == "dropbox")      return CloudProvider::dropbox;
    if (key == "google_drive") return CloudProvider::googleDrive;
    if (key == "proton_drive") return CloudProvider::protonDrive;
    if (key == "onedrive")     return CloudProvider::oneDrive;
    return CloudProvider::none;
}

std::string defaultDocumentsStorageDir()
{
    const auto docs = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory)
                          .getChildFile("MasterMultiTracks");
    docs.createDirectory();
    return docs.getFullPathName().toStdString();
}

std::string detectCloudProviderFolder(CloudProvider p)
{
    if (p == CloudProvider::none)
        return {};

    std::error_code ec;
    const juce::File home = juce::File::getSpecialLocation(juce::File::userHomeDirectory);
    const fs::path homePath = utf8Path(home.getFullPathName().toStdString());

    auto firstExisting = [&](std::initializer_list<fs::path> candidates) -> std::string
    {
        for (const auto& c : candidates)
            if (!c.empty() && fs::is_directory(c, ec))
                return pathToUtf8(c);
        return {};
    };

    auto scanCloudStoragePrefix = [&](const char* prefix) -> std::string
    {
        const fs::path macCloud = homePath / "Library" / "CloudStorage";
        if (fs::is_directory(macCloud, ec))
        {
            for (const auto& entry : fs::directory_iterator(macCloud, ec))
            {
                if (!entry.is_directory(ec)) continue;
                const std::string name = entry.path().filename().string();
                if (name.rfind(prefix, 0) == 0)
                    return pathToUtf8(entry.path());
            }
        }
        return {};
    };

    if (p == CloudProvider::dropbox)
    {
        // Check Dropbox info.json on Windows (%LOCALAPPDATA%/%APPDATA%) and Unix (~/.dropbox)
        for (const fs::path& infoPath : {
                 utf8Path(envVar("LOCALAPPDATA")) / "Dropbox" / "info.json",
                 utf8Path(envVar("APPDATA")) / "Dropbox" / "info.json",
                 homePath / ".dropbox" / "info.json" })
        {
            if (fs::is_regular_file(infoPath, ec))
            {
                const juce::File jf(juce::String::fromUTF8(pathToUtf8(infoPath).c_str()));
                const auto parsed = juce::JSON::parse(jf.loadFileAsString());
                if (auto* root = parsed.getDynamicObject())
                {
                    for (const char* acct : { "personal", "business" })
                    {
                        if (auto* a = root->getProperty(acct).getDynamicObject())
                        {
                            const std::string dp = a->getProperty("path").toString().toStdString();
                            if (!dp.empty() && fs::is_directory(utf8Path(dp), ec))
                                return dp;
                        }
                    }
                }
            }
        }
        if (const auto m = scanCloudStoragePrefix("Dropbox"); !m.empty()) return m;
        return firstExisting({ homePath / "Dropbox" });
    }

    if (p == CloudProvider::googleDrive)
    {
        if (const auto m = scanCloudStoragePrefix("GoogleDrive"); !m.empty()) return m;
        return firstExisting({
            fs::path("G:/My Drive"),
            homePath / "Google Drive" / "My Drive",
            homePath / "Google Drive",
            homePath / "google-drive",
        });
    }

    if (p == CloudProvider::protonDrive)
    {
        if (const auto m = scanCloudStoragePrefix("ProtonDrive"); !m.empty()) return m;
        return firstExisting({
            homePath / "Proton Drive",
            homePath / "ProtonDrive",
            homePath / "proton-drive",
        });
    }

    if (p == CloudProvider::oneDrive)
    {
        for (const char* ev : { "OneDrive", "OneDriveConsumer", "OneDriveCommercial" })
        {
            const std::string val = envVar(ev);
            if (!val.empty() && fs::is_directory(utf8Path(val), ec))
                return val;
        }
        if (const auto m = scanCloudStoragePrefix("OneDrive"); !m.empty()) return m;
        return firstExisting({
            homePath / "OneDrive",
            homePath / "OneDrive - Personal",
        });
    }

    return {};
}

StorageConfig loadStorageConfig(const store::Store& store)
{
    StorageConfig c;
    if (const auto ld = store.settingGet("storage.local_dir"); ld && !ld->empty())
        c.localStorageDir = *ld;
    else
        c.localStorageDir = defaultDocumentsStorageDir();

    if (const auto ce = store.settingGet("cloud.enabled"))
        c.cloudEnabled = (*ce == "1");
    if (const auto cp = store.settingGet("cloud.provider"))
        c.provider = cloudProviderFromKey(*cp);
    if (const auto cf = store.settingGet("cloud.folder"))
        c.cloudFolder = *cf;
    return c;
}

void saveStorageConfig(store::Store& store, const StorageConfig& cfg)
{
    store.settingSet("storage.local_dir",
                     cfg.localStorageDir.empty() ? defaultDocumentsStorageDir() : cfg.localStorageDir);
    store.settingSet("cloud.enabled", cfg.cloudEnabled ? "1" : "0");
    store.settingSet("cloud.provider", cloudProviderKey(cfg.provider));
    store.settingSet("cloud.folder", cfg.cloudFolder);
}

std::string effectiveStorageRoot(const StorageConfig& cfg)
{
    if (cfg.cloudEnabled && !cfg.cloudFolder.empty())
    {
        const fs::path root = utf8Path(cfg.cloudFolder) / "MasterMultiTracks";
        std::error_code ec;
        fs::create_directories(root, ec);
        return pathToUtf8(root);
    }
    const std::string local = cfg.localStorageDir.empty() ? defaultDocumentsStorageDir() : cfg.localStorageDir;
    std::error_code ec;
    fs::create_directories(utf8Path(local), ec);
    return local;
}

std::string albumCloudSettingKey(std::int64_t albumId)
{
    return "album_cloud_" + std::to_string(albumId);
}

AlbumCloudLocation loadAlbumCloudLocation(const store::Store& store, std::int64_t albumId)
{
    AlbumCloudLocation loc;
    loc.albumId = albumId;
    if (albumId <= 0)
        return loc;

    const auto raw = store.settingGet(albumCloudSettingKey(albumId));
    if (!raw || raw->empty())
        return loc;

    const auto parsed = juce::JSON::parse(juce::String::fromUTF8(raw->c_str()));
    if (auto* obj = parsed.getDynamicObject())
    {
        loc.useCustom = static_cast<bool>(obj->getProperty("useCustom"));
        loc.cloudEnabled = obj->hasProperty("cloudEnabled") ? static_cast<bool>(obj->getProperty("cloudEnabled")) : true;
        loc.provider = cloudProviderFromKey(obj->getProperty("provider").toString().toStdString());
        loc.cloudFolder = obj->getProperty("cloudFolder").toString().toStdString();
        loc.subfolder = obj->getProperty("subfolder").toString().toStdString();
    }
    return loc;
}

void saveAlbumCloudLocation(store::Store& store, const AlbumCloudLocation& loc)
{
    if (loc.albumId <= 0)
        return;
    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty("useCustom", loc.useCustom);
    obj->setProperty("cloudEnabled", loc.cloudEnabled);
    obj->setProperty("provider", juce::String::fromUTF8(cloudProviderKey(loc.provider).c_str()));
    obj->setProperty("cloudFolder", juce::String::fromUTF8(loc.cloudFolder.c_str()));
    obj->setProperty("subfolder", juce::String::fromUTF8(loc.subfolder.c_str()));
    store.settingSet(albumCloudSettingKey(loc.albumId),
                     juce::JSON::toString(juce::var(obj.release()), false).toStdString());
}

void clearAlbumCloudLocation(store::Store& store, std::int64_t albumId)
{
    if (albumId <= 0)
        return;
    AlbumCloudLocation cleared;
    cleared.albumId = albumId;
    cleared.useCustom = false;
    saveAlbumCloudLocation(store, cleared);
}

EffectiveAlbumStorage resolveAlbumStorage(const StorageConfig& globalCfg,
                                          const AlbumCloudLocation& albumLoc,
                                          std::int64_t albumId,
                                          const std::string& albumName)
{
    EffectiveAlbumStorage eff;
    const std::string safeAlbum = sanitizeFilename(albumName, "Album_" + std::to_string(std::max<std::int64_t>(albumId, 1)));
    const std::string localDefault = globalCfg.localStorageDir.empty() ? defaultDocumentsStorageDir() : globalCfg.localStorageDir;

    if (!albumLoc.useCustom)
    {
        eff.isCustom = false;
        if (globalCfg.cloudEnabled && !globalCfg.cloudFolder.empty() && globalCfg.provider != CloudProvider::none)
        {
            eff.cloudEnabled = true;
            eff.provider = globalCfg.provider;
            const fs::path root = utf8Path(globalCfg.cloudFolder) / "MasterMultiTracks";
            eff.storageRoot = pathToUtf8(root);
            eff.targetFolder = pathToUtf8(root / "SharedAlbums" / utf8Path(safeAlbum));
        }
        else
        {
            eff.cloudEnabled = false;
            eff.provider = CloudProvider::none;
            eff.storageRoot = localDefault;
            eff.targetFolder = pathToUtf8(utf8Path(localDefault) / "Albums" / utf8Path(safeAlbum));
        }
        return eff;
    }

    eff.isCustom = true;
    const fs::path relSub = sanitizeRelativeSubfolder(albumLoc.subfolder);

    if (albumLoc.cloudEnabled && albumLoc.provider != CloudProvider::none)
    {
        eff.provider = albumLoc.provider;
        if (albumLoc.cloudFolder.empty())
        {
            eff.cloudEnabled = false;
            eff.targetFolder.clear();
            eff.storageRoot = (globalCfg.cloudEnabled && !globalCfg.cloudFolder.empty())
                                  ? pathToUtf8(utf8Path(globalCfg.cloudFolder) / "MasterMultiTracks")
                                  : localDefault;
        }
        else
        {
            eff.cloudEnabled = true;
            const fs::path base = utf8Path(albumLoc.cloudFolder);
            const fs::path target = relSub.empty() ? base : (base / relSub);
            eff.targetFolder = pathToUtf8(target);
            eff.storageRoot = eff.targetFolder;
        }
    }
    else
    {
        eff.cloudEnabled = false;
        eff.provider = CloudProvider::none;
        const fs::path base = !albumLoc.cloudFolder.empty() ? utf8Path(albumLoc.cloudFolder) : utf8Path(localDefault);
        const fs::path target = relSub.empty() ? base : (base / relSub);
        eff.targetFolder = pathToUtf8(target);
        eff.storageRoot = eff.targetFolder;
    }
    return eff;
}

bool exportPortableAlbumDb(const store::Store& srcStore,
                           std::int64_t albumId,
                           const std::string& dstDbPath,
                           const std::unordered_map<std::int64_t, std::string>& variantRelPaths,
                           const std::unordered_map<std::string, std::string>& artworkRelPaths,
                           std::string* errorOut)
{
    const auto srcAlbum = srcStore.album(albumId);
    if (!srcAlbum.has_value())
    {
        if (errorOut) *errorOut = "Source album not found in database.";
        return false;
    }

    std::error_code ec;
    const fs::path dstP = utf8Path(dstDbPath);
    fs::create_directories(dstP.parent_path(), ec);
    fs::remove(dstP, ec);
    fs::remove(dstDbPath + "-wal", ec);
    fs::remove(dstDbPath + "-shm", ec);

    try
    {
        store::Store dst = store::Store::open(dstDbPath);

        store::AlbumRow albCopy = *srcAlbum;
        albCopy.id = 0;
        albCopy.folderPath = ".";
        const std::int64_t newAlbumId = dst.insertAlbum(albCopy);

        // Copy run history cleanly
        const auto srcRuns = srcStore.runsForAlbum(albumId);
        std::unordered_map<std::int64_t, std::int64_t> runMap;
        for (auto it = srcRuns.rbegin(); it != srcRuns.rend(); ++it)
        {
            const std::int64_t nr = dst.startRun(newAlbumId, it->trigger, it->startedAtMs);
            if (it->status == "done")
                dst.finishRun(nr, it->finishedAtMs.value_or(it->startedAtMs), "done",
                              it->measured, it->reused, it->failed, {});
            runMap[it->id] = nr;
        }
        const std::int64_t fallbackRunId = srcRuns.empty()
                                               ? dst.startRun(newAlbumId, "initial", albCopy.addedAtMs)
                                               : runMap.begin()->second;

        // Copy tracks, variants, measurements, series, spots, acks, suggestions, track tags
        const auto srcTracks = srcStore.tracksForAlbum(albumId);
        std::unordered_map<std::int64_t, std::int64_t> trackMap;
        for (const auto& tr : srcTracks)
        {
            store::TrackRow trCopy = tr;
            trCopy.id = 0;
            trCopy.albumId = newAlbumId;
            const std::int64_t newTrackId = dst.insertTrack(trCopy);
            trackMap[tr.id] = newTrackId;

            const auto vars = srcStore.variantsForTrack(tr.id);
            std::unordered_map<std::int64_t, std::int64_t> varMap;
            for (const auto& vr : vars)
            {
                store::VariantRow vrCopy = vr;
                vrCopy.id = 0;
                vrCopy.trackId = newTrackId;
                if (const auto pit = variantRelPaths.find(vr.id); pit != variantRelPaths.end())
                    vrCopy.path = pit->second;
                const std::int64_t nv = dst.upsertVariant(vrCopy);
                varMap[vr.id] = nv;
            }

            const auto hist = srcStore.measurementHistory(tr.id);
            for (const auto& m : hist)
            {
                store::MeasurementRow mCopy = m;
                mCopy.id = 0;
                mCopy.trackId = newTrackId;
                mCopy.variantId = varMap.count(m.variantId) ? varMap[m.variantId]
                                                            : (varMap.empty() ? 0 : varMap.begin()->second);
                mCopy.runId = runMap.count(m.runId) ? runMap[m.runId] : fallbackRunId;
                const std::int64_t nm = dst.insertMeasurement(mCopy);

                if (const auto ser = srcStore.readSeries(m.id))
                {
                    store::SeriesRow sCopy = *ser;
                    sCopy.measurementId = nm;
                    dst.writeSeries(sCopy);
                }
            }

            for (const auto& sp : srcStore.spotsForTrack(tr.id))
            {
                store::SpotRow spCopy = sp;
                spCopy.id = 0;
                spCopy.trackId = newTrackId;
                dst.insertSpot(spCopy);
            }

            for (const auto& ak : srcStore.acksForTrack(tr.id))
                dst.setAck(newTrackId, ak.alertKind, ak.column, ak.createdAtMs);

            for (const auto& sg : srcStore.suggestionsForTrack(tr.id))
            {
                store::SuggestionRow sgCopy = sg;
                sgCopy.id = 0;
                sgCopy.trackId = newTrackId;
                sgCopy.runId = runMap.count(sg.runId) ? runMap[sg.runId] : fallbackRunId;
                const std::int64_t nsg = dst.insertSuggestion(sgCopy);
                if (sg.dismissed)
                    dst.setSuggestionDismissed(nsg, true);
            }

            // Remap track release tags with portable relative artwork path
            TrackReleaseTags tTags = loadTrackTags(srcStore, tr.id, tr.displayName);
            tTags.trackId = newTrackId;
            if (!tTags.artworkPath.empty())
                tTags.artworkPath = remapArtworkPath(tTags.artworkPath, artworkRelPaths, {});
            saveTrackTags(dst, tTags);
        }

        // Copy album release metadata with remapped trackOrder & relative cover art
        AlbumReleaseMeta aMeta = loadAlbumReleaseMeta(srcStore, albumId, albCopy.name);
        aMeta.albumId = newAlbumId;
        if (!aMeta.coverArtPath.empty())
            aMeta.coverArtPath = remapArtworkPath(aMeta.coverArtPath, artworkRelPaths, {});
        for (auto& tid : aMeta.trackOrder)
        {
            if (const auto it = trackMap.find(tid); it != trackMap.end())
                tid = it->second;
        }
        saveAlbumReleaseMeta(dst, aMeta);

        if (const auto refRaw = srcStore.settingGet(refSettingKey(albumId)))
            dst.settingSet(refSettingKey(newAlbumId), *refRaw);

        dst.pushRecentAlbum(newAlbumId, 10);
        return true;
    }
    catch (const std::exception& ex)
    {
        if (errorOut) *errorOut = ex.what();
        return false;
    }
}

std::int64_t importPortableAlbumDb(store::Store& dstStore,
                                   const std::string& srcDbPath,
                                   const std::string& extractedBaseDir,
                                   std::string* errorOut)
{
    try
    {
        store::Store src = store::Store::open(srcDbPath);
        const auto albs = src.albums();
        if (albs.empty())
        {
            if (errorOut) *errorOut = "Portable album database contains no albums.";
            return 0;
        }

        const fs::path baseP = utf8Path(extractedBaseDir);
        const store::AlbumRow& srcAlb = albs.front();

        store::AlbumRow dstAlb = srcAlb;
        dstAlb.id = 0;
        dstAlb.folderPath = pathToUtf8(baseP);
        // Ensure unique folderPath if user restores the same album twice
        if (dstStore.albumByFolder(dstAlb.folderPath).has_value())
        {
            dstAlb.folderPath = pathToUtf8(baseP / (".copy_" + std::to_string(juce::Time::currentTimeMillis())));
        }
        const std::int64_t newAlbumId = dstStore.insertAlbum(dstAlb);

        const auto srcRuns = src.runsForAlbum(srcAlb.id);
        std::unordered_map<std::int64_t, std::int64_t> runMap;
        for (auto it = srcRuns.rbegin(); it != srcRuns.rend(); ++it)
        {
            const std::int64_t nr = dstStore.startRun(newAlbumId, it->trigger, it->startedAtMs);
            if (it->status == "done")
                dstStore.finishRun(nr, it->finishedAtMs.value_or(it->startedAtMs), "done",
                                   it->measured, it->reused, it->failed, {});
            runMap[it->id] = nr;
        }
        const std::int64_t fallbackRunId = srcRuns.empty()
                                               ? dstStore.startRun(newAlbumId, "initial", dstAlb.addedAtMs)
                                               : runMap.begin()->second;

        const auto srcTracks = src.tracksForAlbum(srcAlb.id);
        std::unordered_map<std::int64_t, std::int64_t> trackMap;
        for (const auto& tr : srcTracks)
        {
            store::TrackRow dstTr = tr;
            dstTr.id = 0;
            dstTr.albumId = newAlbumId;
            const std::int64_t newTrackId = dstStore.insertTrack(dstTr);
            trackMap[tr.id] = newTrackId;

            const auto vars = src.variantsForTrack(tr.id);
            std::unordered_map<std::int64_t, std::int64_t> varMap;
            for (const auto& vr : vars)
            {
                store::VariantRow dstVr = vr;
                dstVr.id = 0;
                dstVr.trackId = newTrackId;
                const fs::path vp = utf8Path(vr.path);
                const fs::path resolved = vp.is_relative() ? (baseP / vp) : vp;
                dstVr.path = pathToUtf8(resolved);
                // If an existing variant in dstStore shares exact UNIQUE(path), disambiguate only if different track
                if (const auto existing = dstStore.variantByPath(dstVr.path))
                {
                    if (existing->trackId != newTrackId)
                        dstVr.path = pathToUtf8(resolved) + "#r" + std::to_string(newTrackId);
                }
                const std::int64_t nv = dstStore.upsertVariant(dstVr);
                varMap[vr.id] = nv;
            }

            for (const auto& m : src.measurementHistory(tr.id))
            {
                store::MeasurementRow dstM = m;
                dstM.id = 0;
                dstM.trackId = newTrackId;
                dstM.variantId = varMap.count(m.variantId) ? varMap[m.variantId]
                                                           : (varMap.empty() ? 0 : varMap.begin()->second);
                dstM.runId = runMap.count(m.runId) ? runMap[m.runId] : fallbackRunId;
                const std::int64_t nm = dstStore.insertMeasurement(dstM);

                if (const auto ser = src.readSeries(m.id))
                {
                    store::SeriesRow dstS = *ser;
                    dstS.measurementId = nm;
                    dstStore.writeSeries(dstS);
                }
            }

            for (const auto& sp : src.spotsForTrack(tr.id))
            {
                store::SpotRow dstSp = sp;
                dstSp.id = 0;
                dstSp.trackId = newTrackId;
                dstStore.insertSpot(dstSp);
            }

            for (const auto& ak : src.acksForTrack(tr.id))
                dstStore.setAck(newTrackId, ak.alertKind, ak.column, ak.createdAtMs);

            for (const auto& sg : src.suggestionsForTrack(tr.id))
            {
                store::SuggestionRow dstSg = sg;
                dstSg.id = 0;
                dstSg.trackId = newTrackId;
                dstSg.runId = runMap.count(sg.runId) ? runMap[sg.runId] : fallbackRunId;
                const std::int64_t nsg = dstStore.insertSuggestion(dstSg);
                if (sg.dismissed)
                    dstStore.setSuggestionDismissed(nsg, true);
            }

            TrackReleaseTags tTags = loadTrackTags(src, tr.id, tr.displayName);
            tTags.trackId = newTrackId;
            if (!tTags.artworkPath.empty())
                tTags.artworkPath = remapArtworkPath(tTags.artworkPath, {}, baseP);
            saveTrackTags(dstStore, tTags);
        }

        AlbumReleaseMeta aMeta = loadAlbumReleaseMeta(src, srcAlb.id, dstAlb.name);
        aMeta.albumId = newAlbumId;
        if (!aMeta.coverArtPath.empty())
            aMeta.coverArtPath = remapArtworkPath(aMeta.coverArtPath, {}, baseP);
        for (auto& tid : aMeta.trackOrder)
        {
            if (const auto it = trackMap.find(tid); it != trackMap.end())
                tid = it->second;
        }
        saveAlbumReleaseMeta(dstStore, aMeta);

        if (const auto refRaw = src.settingGet(refSettingKey(srcAlb.id)))
            dstStore.settingSet(refSettingKey(newAlbumId), *refRaw);

        dstStore.pushRecentAlbum(newAlbumId, 10);
        return newAlbumId;
    }
    catch (const std::exception& ex)
    {
        if (errorOut) *errorOut = ex.what();
        return 0;
    }
}

CloudSyncResult syncAlbumToCloud(const store::Store& store,
                                 const albummodel::AlbumSnapshot& snap,
                                 const StorageConfig& cfg)
{
    return syncAlbumToCloud(store, snap, cfg, loadAlbumCloudLocation(store, snap.albumId));
}

CloudSyncResult syncAlbumToCloud(const store::Store& store,
                                 const albummodel::AlbumSnapshot& snap,
                                 const StorageConfig& globalCfg,
                                 const AlbumCloudLocation& albumLoc)
{
    CloudSyncResult res;
    if (snap.albumId <= 0)
    {
        res.error = "Open an album before syncing to cloud storage.";
        return res;
    }

    const EffectiveAlbumStorage eff = resolveAlbumStorage(globalCfg, albumLoc, snap.albumId, snap.name);
    if (!eff.cloudEnabled || eff.targetFolder.empty())
    {
        res.error = "Cloud storage is not enabled or folder is empty for this album.";
        return res;
    }

    const fs::path albumSyncDir = utf8Path(eff.targetFolder);
    std::error_code ec;
    fs::create_directories(albumSyncDir, ec);
    if (ec)
    {
        res.error = "Cloud directory is unavailable: " + ec.message();
        return res;
    }

    const fs::path tracksDir = albumSyncDir / "tracks";
    const fs::path artDir = albumSyncDir / "artwork";
    fs::create_directories(tracksDir, ec);
    fs::create_directories(artDir, ec);

    std::unordered_map<std::int64_t, std::string> variantRelPaths;
    for (const auto& tv : snap.tracks)
    {
        for (const auto& vr : store.variantsForTrack(tv.trackId))
        {
            const fs::path srcP = utf8Path(vr.path);
            if (!fs::is_regular_file(srcP, ec))
                continue;
            const std::string rel = "tracks/" + std::to_string(vr.id) + "_" + srcP.filename().string();
            const fs::path dstP = albumSyncDir / utf8Path(rel);

            const auto srcTm = fs::last_write_time(srcP, ec);
            bool needCopy = true;
            if (fs::is_regular_file(dstP, ec))
            {
                const auto srcSz = fs::file_size(srcP, ec);
                const auto dstSz = fs::file_size(dstP, ec);
                const auto dstTm = fs::last_write_time(dstP, ec);
                if (srcSz == dstSz && srcTm == dstTm)
                    needCopy = false;
            }
            if (needCopy)
            {
                fs::copy_file(srcP, dstP, fs::copy_options::overwrite_existing, ec);
                if (!ec)
                {
                    std::error_code tec;
                    fs::last_write_time(dstP, srcTm, tec);
                    ++res.tracksCopied;
                }
            }
            else
            {
                ++res.tracksSkipped;
            }
            variantRelPaths[vr.id] = rel;
        }
    }

    // Copy album & per-track artwork cleanly into artwork/
    std::unordered_map<std::string, std::string> artRelPaths;
    auto copyArt = [&](const std::string& origArt, const std::string& tagName)
    {
        if (origArt.empty() || artRelPaths.count(origArt))
            return;
        const fs::path srcArt = utf8Path(origArt);
        if (!fs::is_regular_file(srcArt, ec))
            return;
        const std::string rel = "artwork/" + tagName + srcArt.extension().string();
        fs::copy_file(srcArt, albumSyncDir / utf8Path(rel), fs::copy_options::overwrite_existing, ec);
        if (!ec)
            artRelPaths[origArt] = rel;
    };

    const AlbumReleaseMeta aMeta = loadAlbumReleaseMeta(store, snap.albumId, snap.name);
    copyArt(aMeta.coverArtPath, "album_cover");
    for (const auto& tv : snap.tracks)
    {
        const TrackReleaseTags tTags = loadTrackTags(store, tv.trackId, tv.displayName);
        copyArt(tTags.artworkPath, "track_" + std::to_string(tv.trackId));
    }

    // Export portable SQLite album database containing all analysis, spots, acks, suggestions & tags
    const fs::path dbDst = albumSyncDir / "album_database.db";
    std::string dbErr;
    if (!exportPortableAlbumDb(store, snap.albumId, pathToUtf8(dbDst), variantRelPaths, artRelPaths, &dbErr))
    {
        res.error = "Failed writing shared cloud database: " + dbErr;
        return res;
    }

    // Write human-readable manifest
    auto man = std::make_unique<juce::DynamicObject>();
    man->setProperty("provider", juce::String::fromUTF8(cloudProviderDisplayName(eff.provider).c_str()));
    man->setProperty("customLocation", eff.isCustom);
    man->setProperty("subfolder", juce::String::fromUTF8(albumLoc.subfolder.c_str()));
    man->setProperty("albumName", juce::String::fromUTF8(snap.name.c_str()));
    man->setProperty("tracks", static_cast<int>(snap.tracks.size()));
    man->setProperty("syncedAtMs", static_cast<juce::int64>(juce::Time::currentTimeMillis()));
    man->setProperty("database", "album_database.db");
    {
        std::ofstream mf(albumSyncDir / "cloud_manifest.json", std::ios::binary | std::ios::trunc);
        mf << juce::JSON::toString(juce::var(man.release()), false).toStdString();
    }

    res.ok = true;
    res.syncedFolder = pathToUtf8(albumSyncDir);
    return res;
}

CloudImportResult importSharedCloudAlbum(store::Store& dstStore,
                                         const std::string& sharedAlbumFolder)
{
    CloudImportResult res;
    const fs::path folder = utf8Path(sharedAlbumFolder);
    const fs::path dbPath = folder / "album_database.db";
    std::error_code ec;
    if (!fs::is_regular_file(dbPath, ec))
    {
        res.error = "Selected folder does not contain a shared album_database.db file.";
        return res;
    }

    std::string err;
    const std::int64_t newId = importPortableAlbumDb(dstStore, pathToUtf8(dbPath), pathToUtf8(folder), &err);
    if (newId <= 0)
    {
        res.error = err.empty() ? "Failed importing shared album database." : err;
        return res;
    }

    res.ok = true;
    res.albumId = newId;
    if (const auto alb = dstStore.album(newId))
        res.albumName = alb->name;
    return res;
}

} // namespace mm::release
