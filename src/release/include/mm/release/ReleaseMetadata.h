// src/release — Track & Album Release Tagging + Cover Artwork Staging +
// Native Tag Writer (ID3v2.3 for MP3/WAV/AIFF, RIFF INFO for WAV, Vorbis
// Comment + FLAC Picture for FLAC).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "mm/store/Store.h"

namespace mm::release
{

struct TrackReleaseTags
{
    std::int64_t trackId = 0;
    std::string title;
    std::string artist;
    std::string album;
    std::string albumArtist;
    int trackNumber = 0;
    int discNumber = 1;
    std::string year;
    std::string genre;
    std::string composer;
    std::string isrc;
    std::string comment;
    bool explicitContent = false;
    std::string artworkPath;
    int customOrder = 0;
};

struct AlbumReleaseMeta
{
    std::int64_t albumId = 0;
    std::string title;
    std::string artist;
    std::string year;
    std::string genre;
    std::string label;
    std::string upc;
    std::string releaseNotes;
    std::string coverArtPath;
    std::vector<std::int64_t> trackOrder;
};

// JSON persistence via Store::settingSet/Get (schema v1 compatible).
std::string trackTagsSettingKey(std::int64_t trackId);
std::string albumMetaSettingKey(std::int64_t albumId);

std::string serializeTrackTagsJson(const TrackReleaseTags& tags);
TrackReleaseTags deserializeTrackTagsJson(const std::string& jsonStr, std::int64_t trackId);

std::string serializeAlbumMetaJson(const AlbumReleaseMeta& meta);
AlbumReleaseMeta deserializeAlbumMetaJson(const std::string& jsonStr, std::int64_t albumId);

TrackReleaseTags loadTrackTags(const store::Store& store, std::int64_t trackId,
                               const std::string& defaultTitle = {});
void saveTrackTags(store::Store& store, const TrackReleaseTags& tags);

AlbumReleaseMeta loadAlbumReleaseMeta(const store::Store& store, std::int64_t albumId,
                                      const std::string& defaultTitle = {});
void saveAlbumReleaseMeta(store::Store& store, const AlbumReleaseMeta& meta);

// Validates image bytes with JUCE ImageFileFormat and copies into
// <storageRoot>/Artwork/<prefix>_<entityId>.<ext>. Returns staged UTF-8 path,
// or empty string on error (setting errorOut).
std::string stageArtworkImage(const std::string& sourceImagePath,
                              const std::string& storageRoot,
                              const std::string& prefix,
                              std::int64_t entityId,
                              std::string* errorOut = nullptr);

// Produces a tagged copy at dstAudioPath containing metadata + optional embedded
// front cover art (ID3v2.3 for MP3/WAV/AIFF + RIFF INFO for WAV,
// VORBIS_COMMENT + PICTURE for FLAC). Safe, pure C++20 byte-stream writer.
bool writeTaggedAudioCopy(const std::string& srcAudioPath,
                          const std::string& dstAudioPath,
                          const TrackReleaseTags& tags,
                          const std::string& coverArtPath,
                          std::string* errorOut = nullptr);

// Filename sanitization safe for Windows, macOS, and Linux filesystems.
std::string sanitizeFilename(const std::string& raw, const std::string& fallback = "item");

} // namespace mm::release
