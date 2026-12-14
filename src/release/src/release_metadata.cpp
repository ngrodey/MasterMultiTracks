// src/release — Track & Album Release Tagging + Native Binary Tag Writer.
#include "mm/release/ReleaseMetadata.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>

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

std::string lowerExt(const fs::path& p)
{
    std::string ext = p.extension().string();
    for (char& c : ext)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return ext;
}

std::string mimeForImageExt(const std::string& ext)
{
    if (ext == ".png") return "image/png";
    if (ext == ".webp") return "image/webp";
    if (ext == ".gif") return "image/gif";
    if (ext == ".bmp") return "image/bmp";
    return "image/jpeg";
}

bool readFileBytes(const fs::path& p, std::vector<std::uint8_t>& out, std::size_t maxBytes = 64u * 1024u * 1024u)
{
    std::ifstream in(p, std::ios::binary | std::ios::ate);
    if (!in)
        return false;
    const auto sz = in.tellg();
    if (sz < 0 || static_cast<std::size_t>(sz) > maxBytes)
        return false;
    out.resize(static_cast<std::size_t>(sz));
    in.seekg(0, std::ios::beg);
    if (sz > 0 && !in.read(reinterpret_cast<char*>(out.data()), sz))
        return false;
    return true;
}

void writeU32BE(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xff));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xff));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
    out.push_back(static_cast<std::uint8_t>(v & 0xff));
}

void writeU32LE(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    out.push_back(static_cast<std::uint8_t>(v & 0xff));
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
    out.push_back(static_cast<std::uint8_t>((v >> 16) & 0xff));
    out.push_back(static_cast<std::uint8_t>((v >> 24) & 0xff));
}

void writeSyncsafeU32(std::vector<std::uint8_t>& out, std::uint32_t v)
{
    out.push_back(static_cast<std::uint8_t>((v >> 21) & 0x7f));
    out.push_back(static_cast<std::uint8_t>((v >> 14) & 0x7f));
    out.push_back(static_cast<std::uint8_t>((v >> 7) & 0x7f));
    out.push_back(static_cast<std::uint8_t>(v & 0x7f));
}

std::vector<std::uint8_t> buildId3v23Block(const TrackReleaseTags& tags, const std::string& coverArtPath)
{
    std::vector<std::uint8_t> frames;

    auto addTextFrame = [&](const char* id4, const std::string& text)
    {
        if (text.empty())
            return;
        // ID3v2.3 UTF-8 / UTF-16 compatibility: use UTF-16LE BOM for clean unicode or ISO-8859-1.
        // We write encoding=0x01 (UTF-16 with BOM) so non-ASCII titles/artists decode everywhere.
        const juce::String js = juce::String::fromUTF8(text.c_str());
        const auto* u16 = js.toUTF16().getAddress();
        std::vector<std::uint8_t> payload;
        payload.push_back(0x01); // UTF-16 with BOM
        payload.push_back(0xff);
        payload.push_back(0xfe);
        if (u16 != nullptr)
        {
            for (std::size_t i = 0; u16[i] != 0; ++i)
            {
                const std::uint16_t ch = static_cast<std::uint16_t>(u16[i]);
                payload.push_back(static_cast<std::uint8_t>(ch & 0xff));
                payload.push_back(static_cast<std::uint8_t>((ch >> 8) & 0xff));
            }
        }
        frames.insert(frames.end(), id4, id4 + 4);
        writeU32BE(frames, static_cast<std::uint32_t>(payload.size()));
        frames.push_back(0x00);
        frames.push_back(0x00);
        frames.insert(frames.end(), payload.begin(), payload.end());
    };

    addTextFrame("TIT2", tags.title);
    addTextFrame("TPE1", tags.artist);
    addTextFrame("TALB", tags.album);
    addTextFrame("TPE2", tags.albumArtist.empty() ? tags.artist : tags.albumArtist);
    if (tags.trackNumber > 0)
        addTextFrame("TRCK", std::to_string(tags.trackNumber));
    if (tags.discNumber > 0)
        addTextFrame("TPOS", std::to_string(tags.discNumber));
    addTextFrame("TYER", tags.year);
    addTextFrame("TCON", tags.genre);
    addTextFrame("TCOM", tags.composer);
    addTextFrame("TSRC", tags.isrc);

    if (!tags.comment.empty())
    {
        const juce::String js = juce::String::fromUTF8(tags.comment.c_str());
        const auto* u16 = js.toUTF16().getAddress();
        std::vector<std::uint8_t> payload;
        payload.push_back(0x01); // UTF-16 BOM
        payload.push_back('e'); payload.push_back('n'); payload.push_back('g');
        // Empty short description (UTF-16 null terminator)
        payload.push_back(0xff); payload.push_back(0xfe);
        payload.push_back(0x00); payload.push_back(0x00);
        // Comment body
        payload.push_back(0xff); payload.push_back(0xfe);
        if (u16 != nullptr)
        {
            for (std::size_t i = 0; u16[i] != 0; ++i)
            {
                const std::uint16_t ch = static_cast<std::uint16_t>(u16[i]);
                payload.push_back(static_cast<std::uint8_t>(ch & 0xff));
                payload.push_back(static_cast<std::uint8_t>((ch >> 8) & 0xff));
            }
        }
        frames.insert(frames.end(), { 'C', 'O', 'M', 'M' });
        writeU32BE(frames, static_cast<std::uint32_t>(payload.size()));
        frames.push_back(0x00);
        frames.push_back(0x00);
        frames.insert(frames.end(), payload.begin(), payload.end());
    }

    if (!coverArtPath.empty())
    {
        std::vector<std::uint8_t> imgBytes;
        const fs::path cp = utf8Path(coverArtPath);
        if (readFileBytes(cp, imgBytes, 16u * 1024u * 1024u) && !imgBytes.empty())
        {
            const std::string mime = mimeForImageExt(lowerExt(cp));
            std::vector<std::uint8_t> payload;
            payload.push_back(0x00); // ISO-8859-1 MIME/desc
            payload.insert(payload.end(), mime.begin(), mime.end());
            payload.push_back(0x00);
            payload.push_back(0x03); // Picture type 3: Cover (front)
            payload.push_back(0x00); // Empty description
            payload.insert(payload.end(), imgBytes.begin(), imgBytes.end());

            frames.insert(frames.end(), { 'A', 'P', 'I', 'C' });
            writeU32BE(frames, static_cast<std::uint32_t>(payload.size()));
            frames.push_back(0x00);
            frames.push_back(0x00);
            frames.insert(frames.end(), payload.begin(), payload.end());
        }
    }

    if (frames.empty())
        return {};

    std::vector<std::uint8_t> block;
    block.reserve(10 + frames.size());
    block.push_back('I'); block.push_back('D'); block.push_back('3');
    block.push_back(0x03); block.push_back(0x00); // v2.3.0
    block.push_back(0x00);
    writeSyncsafeU32(block, static_cast<std::uint32_t>(frames.size()));
    block.insert(block.end(), frames.begin(), frames.end());
    return block;
}

bool writeAllBytes(const fs::path& dst, const std::vector<std::uint8_t>& data, std::string* err)
{
    std::error_code ec;
    fs::create_directories(dst.parent_path(), ec);
    std::ofstream out(dst, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        if (err) *err = "Cannot open output file: " + pathToUtf8(dst);
        return false;
    }
    if (!data.empty())
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!out.good())
    {
        if (err) *err = "Failed writing output file: " + pathToUtf8(dst);
        return false;
    }
    return true;
}

bool tagMp3(const std::vector<std::uint8_t>& src, const fs::path& dst,
            const std::vector<std::uint8_t>& id3, std::string* err)
{
    std::size_t audioStart = 0;
    if (src.size() >= 10 && src[0] == 'I' && src[1] == 'D' && src[2] == '3')
    {
        const std::uint32_t tagSize =
            ((static_cast<std::uint32_t>(src[6]) & 0x7f) << 21)
            | ((static_cast<std::uint32_t>(src[7]) & 0x7f) << 14)
            | ((static_cast<std::uint32_t>(src[8]) & 0x7f) << 7)
            | (static_cast<std::uint32_t>(src[9]) & 0x7f);
        audioStart = std::min(src.size(), static_cast<std::size_t>(10 + tagSize));
    }
    std::vector<std::uint8_t> out;
    out.reserve(id3.size() + (src.size() - audioStart));
    out.insert(out.end(), id3.begin(), id3.end());
    out.insert(out.end(), src.begin() + static_cast<std::ptrdiff_t>(audioStart), src.end());
    return writeAllBytes(dst, out, err);
}

bool tagWav(const std::vector<std::uint8_t>& src, const fs::path& dst,
            const TrackReleaseTags& tags, const std::vector<std::uint8_t>& id3, std::string* err)
{
    if (src.size() < 12 || src[0] != 'R' || src[1] != 'I' || src[2] != 'F' || src[3] != 'F'
        || src[8] != 'W' || src[9] != 'A' || src[10] != 'V' || src[11] != 'E')
    {
        return writeAllBytes(dst, src, err);
    }

    // Build LIST/INFO subchunks
    std::vector<std::uint8_t> infoSub;
    auto addInfo = [&](const char* fourcc, const std::string& val)
    {
        if (val.empty()) return;
        const std::uint32_t len = static_cast<std::uint32_t>(val.size() + 1);
        infoSub.insert(infoSub.end(), fourcc, fourcc + 4);
        writeU32LE(infoSub, len);
        infoSub.insert(infoSub.end(), val.begin(), val.end());
        infoSub.push_back(0x00);
        if ((len & 1u) != 0u)
            infoSub.push_back(0x00);
    };
    addInfo("INAM", tags.title);
    addInfo("IART", tags.artist);
    addInfo("IPRD", tags.album);
    if (tags.trackNumber > 0) addInfo("ITRK", std::to_string(tags.trackNumber));
    addInfo("ICRD", tags.year);
    addInfo("IGNR", tags.genre);
    addInfo("ICMT", tags.comment);

    std::vector<std::uint8_t> out = src;
    if ((out.size() & 1u) != 0u)
        out.push_back(0x00);

    if (!infoSub.empty())
    {
        out.insert(out.end(), { 'L', 'I', 'S', 'T' });
        writeU32LE(out, static_cast<std::uint32_t>(4 + infoSub.size()));
        out.insert(out.end(), { 'I', 'N', 'F', 'O' });
        out.insert(out.end(), infoSub.begin(), infoSub.end());
    }

    if (!id3.empty())
    {
        out.insert(out.end(), { 'i', 'd', '3', ' ' });
        writeU32LE(out, static_cast<std::uint32_t>(id3.size()));
        out.insert(out.end(), id3.begin(), id3.end());
        if ((id3.size() & 1u) != 0u)
            out.push_back(0x00);
    }

    const std::uint32_t riffSize = static_cast<std::uint32_t>(out.size() - 8);
    out[4] = static_cast<std::uint8_t>(riffSize & 0xff);
    out[5] = static_cast<std::uint8_t>((riffSize >> 8) & 0xff);
    out[6] = static_cast<std::uint8_t>((riffSize >> 16) & 0xff);
    out[7] = static_cast<std::uint8_t>((riffSize >> 24) & 0xff);
    return writeAllBytes(dst, out, err);
}

bool tagAiff(const std::vector<std::uint8_t>& src, const fs::path& dst,
             const std::vector<std::uint8_t>& id3, std::string* err)
{
    if (src.size() < 12 || src[0] != 'F' || src[1] != 'O' || src[2] != 'R' || src[3] != 'M')
        return writeAllBytes(dst, src, err);
    std::vector<std::uint8_t> out = src;
    if (!id3.empty())
    {
        if ((out.size() & 1u) != 0u)
            out.push_back(0x00);
        out.insert(out.end(), { 'I', 'D', '3', ' ' });
        writeU32BE(out, static_cast<std::uint32_t>(id3.size()));
        out.insert(out.end(), id3.begin(), id3.end());
        if ((id3.size() & 1u) != 0u)
            out.push_back(0x00);
        const std::uint32_t formSize = static_cast<std::uint32_t>(out.size() - 8);
        out[4] = static_cast<std::uint8_t>((formSize >> 24) & 0xff);
        out[5] = static_cast<std::uint8_t>((formSize >> 16) & 0xff);
        out[6] = static_cast<std::uint8_t>((formSize >> 8) & 0xff);
        out[7] = static_cast<std::uint8_t>(formSize & 0xff);
    }
    return writeAllBytes(dst, out, err);
}

bool tagFlac(const std::vector<std::uint8_t>& src, const fs::path& dst,
             const TrackReleaseTags& tags, const std::string& coverArtPath, std::string* err)
{
    if (src.size() < 8 || src[0] != 'f' || src[1] != 'L' || src[2] != 'a' || src[3] != 'C')
        return writeAllBytes(dst, src, err);

    struct Block { std::uint8_t type; std::vector<std::uint8_t> data; };
    std::vector<Block> kept;
    std::size_t pos = 4;
    bool isLast = false;
    while (!isLast && pos + 4 <= src.size())
    {
        const std::uint8_t hdr = src[pos];
        isLast = (hdr & 0x80) != 0;
        const std::uint8_t type = hdr & 0x7f;
        const std::uint32_t len = (static_cast<std::uint32_t>(src[pos + 1]) << 16)
                                  | (static_cast<std::uint32_t>(src[pos + 2]) << 8)
                                  | static_cast<std::uint32_t>(src[pos + 3]);
        pos += 4;
        if (pos + len > src.size())
            return writeAllBytes(dst, src, err);
        // Strip old Vorbis comments (4), Picture (6), and Padding (1); keep StreamInfo (0), SeekTable (3), etc.
        if (type != 4 && type != 6 && type != 1)
        {
            kept.push_back({ type, std::vector<std::uint8_t>(src.begin() + static_cast<std::ptrdiff_t>(pos),
                                                             src.begin() + static_cast<std::ptrdiff_t>(pos + len)) });
        }
        pos += len;
    }

    // Build Vorbis comment block (type 4)
    std::vector<std::string> comments;
    auto addVc = [&](const char* key, const std::string& val)
    {
        if (!val.empty()) comments.push_back(std::string(key) + "=" + val);
    };
    addVc("TITLE", tags.title);
    addVc("ARTIST", tags.artist);
    addVc("ALBUM", tags.album);
    addVc("ALBUMARTIST", tags.albumArtist.empty() ? tags.artist : tags.albumArtist);
    if (tags.trackNumber > 0) addVc("TRACKNUMBER", std::to_string(tags.trackNumber));
    if (tags.discNumber > 0) addVc("DISCNUMBER", std::to_string(tags.discNumber));
    addVc("DATE", tags.year);
    addVc("GENRE", tags.genre);
    addVc("COMPOSER", tags.composer);
    addVc("ISRC", tags.isrc);
    addVc("COMMENT", tags.comment);
    if (tags.explicitContent) addVc("EXPLICIT", "1");

    if (!comments.empty())
    {
        std::vector<std::uint8_t> vc;
        const std::string vendor = "MasterMultiTracks";
        writeU32LE(vc, static_cast<std::uint32_t>(vendor.size()));
        vc.insert(vc.end(), vendor.begin(), vendor.end());
        writeU32LE(vc, static_cast<std::uint32_t>(comments.size()));
        for (const auto& c : comments)
        {
            writeU32LE(vc, static_cast<std::uint32_t>(c.size()));
            vc.insert(vc.end(), c.begin(), c.end());
        }
        kept.push_back({ 4, std::move(vc) });
    }

    // Build Picture block (type 6) if artwork present
    if (!coverArtPath.empty())
    {
        std::vector<std::uint8_t> imgBytes;
        const fs::path cp = utf8Path(coverArtPath);
        if (readFileBytes(cp, imgBytes, 15u * 1024u * 1024u) && !imgBytes.empty())
        {
            const std::string mime = mimeForImageExt(lowerExt(cp));
            std::vector<std::uint8_t> pic;
            writeU32BE(pic, 3); // Front cover
            writeU32BE(pic, static_cast<std::uint32_t>(mime.size()));
            pic.insert(pic.end(), mime.begin(), mime.end());
            writeU32BE(pic, 0); // description length
            writeU32BE(pic, 0); writeU32BE(pic, 0); writeU32BE(pic, 0); writeU32BE(pic, 0); // dims
            writeU32BE(pic, static_cast<std::uint32_t>(imgBytes.size()));
            pic.insert(pic.end(), imgBytes.begin(), imgBytes.end());
            kept.push_back({ 6, std::move(pic) });
        }
    }

    std::vector<std::uint8_t> out = { 'f', 'L', 'a', 'C' };
    for (std::size_t i = 0; i < kept.size(); ++i)
    {
        const bool last = (i + 1 == kept.size());
        const std::uint8_t hdr = static_cast<std::uint8_t>((last ? 0x80 : 0x00) | (kept[i].type & 0x7f));
        const std::uint32_t len = static_cast<std::uint32_t>(kept[i].data.size());
        out.push_back(hdr);
        out.push_back(static_cast<std::uint8_t>((len >> 16) & 0xff));
        out.push_back(static_cast<std::uint8_t>((len >> 8) & 0xff));
        out.push_back(static_cast<std::uint8_t>(len & 0xff));
        out.insert(out.end(), kept[i].data.begin(), kept[i].data.end());
    }
    out.insert(out.end(), src.begin() + static_cast<std::ptrdiff_t>(pos), src.end());
    return writeAllBytes(dst, out, err);
}
} // namespace

std::string trackTagsSettingKey(std::int64_t trackId)
{
    return "track_tags_" + std::to_string(trackId);
}

std::string albumMetaSettingKey(std::int64_t albumId)
{
    return "album_release_" + std::to_string(albumId);
}

std::string serializeTrackTagsJson(const TrackReleaseTags& tags)
{
    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty("trackId", static_cast<juce::int64>(tags.trackId));
    obj->setProperty("title", juce::String::fromUTF8(tags.title.c_str()));
    obj->setProperty("artist", juce::String::fromUTF8(tags.artist.c_str()));
    obj->setProperty("album", juce::String::fromUTF8(tags.album.c_str()));
    obj->setProperty("albumArtist", juce::String::fromUTF8(tags.albumArtist.c_str()));
    obj->setProperty("trackNumber", tags.trackNumber);
    obj->setProperty("discNumber", tags.discNumber);
    obj->setProperty("year", juce::String::fromUTF8(tags.year.c_str()));
    obj->setProperty("genre", juce::String::fromUTF8(tags.genre.c_str()));
    obj->setProperty("composer", juce::String::fromUTF8(tags.composer.c_str()));
    obj->setProperty("isrc", juce::String::fromUTF8(tags.isrc.c_str()));
    obj->setProperty("comment", juce::String::fromUTF8(tags.comment.c_str()));
    obj->setProperty("explicitContent", tags.explicitContent);
    obj->setProperty("artworkPath", juce::String::fromUTF8(tags.artworkPath.c_str()));
    obj->setProperty("customOrder", tags.customOrder);
    return juce::JSON::toString(juce::var(obj.release()), true).toStdString();
}

TrackReleaseTags deserializeTrackTagsJson(const std::string& jsonStr, std::int64_t trackId)
{
    TrackReleaseTags t;
    t.trackId = trackId;
    const auto parsed = juce::JSON::parse(juce::String::fromUTF8(jsonStr.c_str()));
    if (auto* obj = parsed.getDynamicObject())
    {
        auto str = [&](const char* k) -> std::string { return obj->getProperty(k).toString().toStdString(); };
        t.title = str("title");
        t.artist = str("artist");
        t.album = str("album");
        t.albumArtist = str("albumArtist");
        if (obj->hasProperty("trackNumber")) t.trackNumber = static_cast<int>(obj->getProperty("trackNumber"));
        if (obj->hasProperty("discNumber")) t.discNumber = std::max(1, static_cast<int>(obj->getProperty("discNumber")));
        t.year = str("year");
        t.genre = str("genre");
        t.composer = str("composer");
        t.isrc = str("isrc");
        t.comment = str("comment");
        t.explicitContent = static_cast<bool>(obj->getProperty("explicitContent"));
        t.artworkPath = str("artworkPath");
        if (obj->hasProperty("customOrder")) t.customOrder = static_cast<int>(obj->getProperty("customOrder"));
    }
    return t;
}

std::string serializeAlbumMetaJson(const AlbumReleaseMeta& meta)
{
    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty("albumId", static_cast<juce::int64>(meta.albumId));
    obj->setProperty("title", juce::String::fromUTF8(meta.title.c_str()));
    obj->setProperty("artist", juce::String::fromUTF8(meta.artist.c_str()));
    obj->setProperty("year", juce::String::fromUTF8(meta.year.c_str()));
    obj->setProperty("genre", juce::String::fromUTF8(meta.genre.c_str()));
    obj->setProperty("label", juce::String::fromUTF8(meta.label.c_str()));
    obj->setProperty("upc", juce::String::fromUTF8(meta.upc.c_str()));
    obj->setProperty("releaseNotes", juce::String::fromUTF8(meta.releaseNotes.c_str()));
    obj->setProperty("coverArtPath", juce::String::fromUTF8(meta.coverArtPath.c_str()));
    juce::Array<juce::var> arr;
    for (auto id : meta.trackOrder)
        arr.add(static_cast<juce::int64>(id));
    obj->setProperty("trackOrder", juce::var(arr));
    return juce::JSON::toString(juce::var(obj.release()), true).toStdString();
}

AlbumReleaseMeta deserializeAlbumMetaJson(const std::string& jsonStr, std::int64_t albumId)
{
    AlbumReleaseMeta m;
    m.albumId = albumId;
    const auto parsed = juce::JSON::parse(juce::String::fromUTF8(jsonStr.c_str()));
    if (auto* obj = parsed.getDynamicObject())
    {
        auto str = [&](const char* k) -> std::string { return obj->getProperty(k).toString().toStdString(); };
        m.title = str("title");
        m.artist = str("artist");
        m.year = str("year");
        m.genre = str("genre");
        m.label = str("label");
        m.upc = str("upc");
        m.releaseNotes = str("releaseNotes");
        m.coverArtPath = str("coverArtPath");
        if (auto* arr = obj->getProperty("trackOrder").getArray())
        {
            for (const auto& v : *arr)
                m.trackOrder.push_back(static_cast<std::int64_t>(static_cast<juce::int64>(v)));
        }
    }
    return m;
}

TrackReleaseTags loadTrackTags(const store::Store& store, std::int64_t trackId,
                               const std::string& defaultTitle)
{
    if (const auto raw = store.settingGet(trackTagsSettingKey(trackId)))
    {
        auto tags = deserializeTrackTagsJson(*raw, trackId);
        if (tags.title.empty())
            tags.title = defaultTitle;
        return tags;
    }
    TrackReleaseTags def;
    def.trackId = trackId;
    def.title = defaultTitle;
    return def;
}

void saveTrackTags(store::Store& store, const TrackReleaseTags& tags)
{
    store.settingSet(trackTagsSettingKey(tags.trackId), serializeTrackTagsJson(tags));
}

AlbumReleaseMeta loadAlbumReleaseMeta(const store::Store& store, std::int64_t albumId,
                                      const std::string& defaultTitle)
{
    if (const auto raw = store.settingGet(albumMetaSettingKey(albumId)))
    {
        auto meta = deserializeAlbumMetaJson(*raw, albumId);
        if (meta.title.empty())
            meta.title = defaultTitle;
        return meta;
    }
    AlbumReleaseMeta def;
    def.albumId = albumId;
    def.title = defaultTitle;
    return def;
}

void saveAlbumReleaseMeta(store::Store& store, const AlbumReleaseMeta& meta)
{
    store.settingSet(albumMetaSettingKey(meta.albumId), serializeAlbumMetaJson(meta));
}

std::string stageArtworkImage(const std::string& sourceImagePath,
                              const std::string& storageRoot,
                              const std::string& prefix,
                              std::int64_t entityId,
                              std::string* errorOut)
{
    const juce::File srcFile(juce::String::fromUTF8(sourceImagePath.c_str()));
    if (!srcFile.existsAsFile())
    {
        if (errorOut) *errorOut = "Selected image file does not exist.";
        return {};
    }

    const juce::Image img = juce::ImageFileFormat::loadFrom(srcFile);
    if (!img.isValid())
    {
        if (errorOut) *errorOut = "Unsupported or unreadable image format (use PNG, JPG, GIF, or BMP).";
        return {};
    }

    std::string ext = srcFile.getFileExtension().toLowerCase().toStdString();
    if (ext.empty()) ext = ".png";

    const fs::path artDir = utf8Path(storageRoot) / "Artwork";
    std::error_code ec;
    fs::create_directories(artDir, ec);
    if (ec)
    {
        if (errorOut) *errorOut = "Could not create artwork staging folder: " + ec.message();
        return {};
    }

    const std::string fname = sanitizeFilename(prefix, "art") + "_" + std::to_string(entityId) + ext;
    const fs::path dst = artDir / utf8Path(fname);
    if (utf8Path(sourceImagePath) != dst)
    {
        fs::copy_file(utf8Path(sourceImagePath), dst, fs::copy_options::overwrite_existing, ec);
        if (ec)
        {
            if (errorOut) *errorOut = "Could not copy image to staging folder: " + ec.message();
            return {};
        }
    }
    return pathToUtf8(dst);
}

bool writeTaggedAudioCopy(const std::string& srcAudioPath,
                          const std::string& dstAudioPath,
                          const TrackReleaseTags& tags,
                          const std::string& coverArtPath,
                          std::string* errorOut)
{
    const fs::path srcP = utf8Path(srcAudioPath);
    const fs::path dstP = utf8Path(dstAudioPath);
    std::vector<std::uint8_t> bytes;
    if (!readFileBytes(srcP, bytes, 1024u * 1024u * 1024u))
    {
        if (errorOut) *errorOut = "Failed reading source audio file: " + srcAudioPath;
        return false;
    }

    const std::string ext = lowerExt(srcP);
    const std::vector<std::uint8_t> id3 = buildId3v23Block(tags, coverArtPath);

    if (ext == ".mp3")
        return tagMp3(bytes, dstP, id3, errorOut);
    if (ext == ".wav")
        return tagWav(bytes, dstP, tags, id3, errorOut);
    if (ext == ".aiff" || ext == ".aif")
        return tagAiff(bytes, dstP, id3, errorOut);
    if (ext == ".flac")
        return tagFlac(bytes, dstP, tags, coverArtPath, errorOut);

    return writeAllBytes(dstP, bytes, errorOut);
}

std::string sanitizeFilename(const std::string& raw, const std::string& fallback)
{
    std::string out;
    out.reserve(raw.size());
    for (unsigned char ch : raw)
    {
        if (ch < 32 || ch == '<' || ch == '>' || ch == ':' || ch == '"'
            || ch == '/' || ch == '\\' || ch == '|' || ch == '?' || ch == '*')
        {
            out.push_back('_');
        }
        else
        {
            out.push_back(static_cast<char>(ch));
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.'))
        out.pop_back();
    while (!out.empty() && out.front() == ' ')
        out.erase(out.begin());
    return out.empty() ? fallback : out;
}

} // namespace mm::release
