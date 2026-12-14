// src/release — Album Packager implementation (cross-platform juce::ZipFile::Builder).
#include "mm/release/AlbumPackager.h"

#include "mm/release/ReleaseMetadata.h"
#include "mm/report/SpotReport.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <unordered_set>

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
} // namespace

ZipExportResult exportAlbumReleaseZip(store::Store& store,
                                      const albummodel::AlbumSnapshot& snap,
                                      const store::ThresholdConfig& thresholds,
                                      const std::string& outputZipPath)
{
    ZipExportResult res;
    res.zipPath = outputZipPath;

    if (snap.albumId <= 0)
    {
        res.error = "No open album to export.";
        return res;
    }

    const AlbumReleaseMeta albumMeta = loadAlbumReleaseMeta(store, snap.albumId, snap.name);

    // Build ordered list of tracks honoring albumMeta.trackOrder first
    std::vector<const albummodel::TrackView*> ordered;
    std::unordered_set<std::int64_t> seen;
    for (std::int64_t tid : albumMeta.trackOrder)
    {
        for (const auto& tv : snap.tracks)
        {
            if (tv.trackId == tid && seen.insert(tid).second)
            {
                ordered.push_back(&tv);
                break;
            }
        }
    }
    for (const auto& tv : snap.tracks)
    {
        if (seen.insert(tv.trackId).second)
            ordered.push_back(&tv);
    }

    const fs::path tempStage = fs::temp_directory_path()
                               / ("mm_zip_stage_" + std::to_string(snap.albumId) + "_"
                                  + std::to_string(juce::Time::currentTimeMillis()));
    std::error_code ec;
    fs::remove_all(tempStage, ec);
    fs::create_directories(tempStage, ec);

    juce::ZipFile::Builder builder;

    // 1. Package cover art if staged
    if (!albumMeta.coverArtPath.empty())
    {
        const fs::path coverP = utf8Path(albumMeta.coverArtPath);
        if (fs::exists(coverP, ec))
        {
            const std::string coverEntry = "cover" + coverP.extension().string();
            builder.addFile(juce::File(juce::String::fromUTF8(albumMeta.coverArtPath.c_str())),
                            5, juce::String::fromUTF8(coverEntry.c_str()));
        }
    }

    // 2. Tag & stage every present track file
    auto manifestRoot = std::make_unique<juce::DynamicObject>();
    manifestRoot->setProperty("albumName", juce::String::fromUTF8(albumMeta.title.c_str()));
    manifestRoot->setProperty("artist", juce::String::fromUTF8(albumMeta.artist.c_str()));
    manifestRoot->setProperty("year", juce::String::fromUTF8(albumMeta.year.c_str()));
    manifestRoot->setProperty("genre", juce::String::fromUTF8(albumMeta.genre.c_str()));
    manifestRoot->setProperty("label", juce::String::fromUTF8(albumMeta.label.c_str()));
    manifestRoot->setProperty("upc", juce::String::fromUTF8(albumMeta.upc.c_str()));
    manifestRoot->setProperty("releaseNotes", juce::String::fromUTF8(albumMeta.releaseNotes.c_str()));
    manifestRoot->setProperty("meanIntegratedLufs", snap.stats.meanIntegratedLufs);
    manifestRoot->setProperty("spreadLu", snap.stats.spreadLu);

    juce::Array<juce::var> tracksArr;
    int seq = 0;
    for (const auto* tv : ordered)
    {
        if (tv->missing || tv->primaryPath.empty())
            continue;
        ++seq;

        TrackReleaseTags tags = loadTrackTags(store, tv->trackId, tv->displayName);
        if (tags.artist.empty()) tags.artist = albumMeta.artist;
        if (tags.album.empty()) tags.album = albumMeta.title;
        if (tags.year.empty()) tags.year = albumMeta.year;
        if (tags.genre.empty()) tags.genre = albumMeta.genre;
        if (tags.trackNumber <= 0) tags.trackNumber = seq;

        const std::string effectiveArt = !tags.artworkPath.empty() ? tags.artworkPath : albumMeta.coverArtPath;
        const fs::path srcP = utf8Path(tv->primaryPath);
        const std::string ext = srcP.extension().string();

        char numBuf[16];
        std::snprintf(numBuf, sizeof(numBuf), "%02d - ", seq);
        const std::string zipEntryName = std::string(numBuf) + sanitizeFilename(tags.title, "track") + ext;
        const fs::path stagedTrack = tempStage / utf8Path(zipEntryName);

        std::string tagErr;
        if (!writeTaggedAudioCopy(tv->primaryPath, stagedTrack.string(), tags, effectiveArt, &tagErr))
        {
            fs::remove_all(tempStage, ec);
            res.error = tagErr.empty() ? ("Failed staging track: " + tv->displayName) : tagErr;
            return res;
        }

        const bool compressedExt = (ext == ".mp3" || ext == ".flac" || ext == ".MP3" || ext == ".FLAC");
        builder.addFile(juce::File(juce::String::fromUTF8(stagedTrack.string().c_str())),
                        compressedExt ? 0 : 5,
                        juce::String::fromUTF8(zipEntryName.c_str()));
        ++res.tracksExported;

        // Include track-specific artwork separately in artwork/ folder if present
        if (!tags.artworkPath.empty() && tags.artworkPath != albumMeta.coverArtPath)
        {
            const fs::path tartP = utf8Path(tags.artworkPath);
            if (fs::exists(tartP, ec))
            {
                const std::string artEntry = "artwork/" + std::string(numBuf)
                                             + sanitizeFilename(tags.title, "track") + tartP.extension().string();
                builder.addFile(juce::File(juce::String::fromUTF8(tags.artworkPath.c_str())),
                                5, juce::String::fromUTF8(artEntry.c_str()));
            }
        }

        auto tObj = std::make_unique<juce::DynamicObject>();
        tObj->setProperty("trackNumber", tags.trackNumber);
        tObj->setProperty("file", juce::String::fromUTF8(zipEntryName.c_str()));
        tObj->setProperty("title", juce::String::fromUTF8(tags.title.c_str()));
        tObj->setProperty("artist", juce::String::fromUTF8(tags.artist.c_str()));
        tObj->setProperty("isrc", juce::String::fromUTF8(tags.isrc.c_str()));
        tObj->setProperty("explicit", tags.explicitContent);
        tObj->setProperty("integratedLufs", tv->active.integratedLufs);
        tObj->setProperty("truePeakDbtp", tv->active.truePeakDbtp);
        tObj->setProperty("lraLu", tv->active.lraLu);
        tracksArr.add(juce::var(tObj.release()));
    }
    manifestRoot->setProperty("tracks", juce::var(tracksArr));

    // 3. Stage release_manifest.json + spot_report.html
    const fs::path manifestPath = tempStage / "release_manifest.json";
    {
        std::ofstream mf(manifestPath, std::ios::binary | std::ios::trunc);
        mf << juce::JSON::toString(juce::var(manifestRoot.release()), false).toStdString();
    }
    builder.addFile(juce::File(juce::String::fromUTF8(manifestPath.string().c_str())),
                    6, "release_manifest.json");

    const fs::path reportPath = tempStage / "spot_report.html";
    {
        const auto repData = report::collectSpotReportData(store, snap, thresholds);
        std::ofstream rf(reportPath, std::ios::binary | std::ios::trunc);
        rf << report::renderInteractiveHtml(repData);
    }
    builder.addFile(juce::File(juce::String::fromUTF8(reportPath.string().c_str())),
                    6, "spot_report.html");

    // 4. Write ZIP atomically
    const juce::File outZip(juce::String::fromUTF8(outputZipPath.c_str()));
    outZip.getParentDirectory().createDirectory();
    const juce::File tmpZip = outZip.getSiblingFile(outZip.getFileName() + ".tmp");
    tmpZip.deleteFile();

    {
        juce::FileOutputStream fos(tmpZip);
        if (!fos.openedOk())
        {
            fs::remove_all(tempStage, ec);
            res.error = "Cannot create ZIP file: " + outputZipPath;
            return res;
        }
        if (!builder.writeToStream(fos, nullptr))
        {
            fos.flush();
            tmpZip.deleteFile();
            fs::remove_all(tempStage, ec);
            res.error = "Failed writing ZIP stream.";
            return res;
        }
        fos.flush();
    }

    if (!tmpZip.moveFileTo(outZip))
    {
        tmpZip.deleteFile();
        fs::remove_all(tempStage, ec);
        res.error = "Failed finalizing ZIP archive.";
        return res;
    }

    fs::remove_all(tempStage, ec);
    res.ok = true;
    return res;
}

} // namespace mm::release
