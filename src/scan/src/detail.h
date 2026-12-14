// src/scan internal helpers shared by pairing.cpp / scanner.cpp.
#pragma once

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>

#include "mm/scan/Scan.h"

namespace mm::scan
{
namespace fs = std::filesystem;

// ASCII case fold. Deliberately ASCII-only: OQ-03's "case-insensitive" rule
// is pinned for MVP to invariant simple case folding of [A-Za-z]; Unicode
// full case folding is a recorded v2 hardening item (Turkish-i etc.).
inline std::string foldAscii(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (const char c : s)
        out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
    return out;
}

// UTF-8 std::string <-> std::filesystem::path without touching the native
// narrow (ANSI) encoding: char8_t source is treated as UTF-8 by C++20 path.
inline fs::path utf8ToPath(const std::string& utf8)
{
    const std::u8string u8(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size());
    return fs::path(u8);
}

inline std::string pathToUtf8(const fs::path& p)
{
    const std::u8string u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

// Split a path string into (parent-dir utf8, filename utf8) on the last
// separator ('/' or '\\'). Pure string ops keep pairing testable on POSIX.
inline std::pair<std::string, std::string> splitPath(const std::string& utf8Path)
{
    const auto pos = utf8Path.find_last_of("/\\");
    if (pos == std::string::npos)
        return {"", utf8Path};
    return {utf8Path.substr(0, pos), utf8Path.substr(pos + 1)};
}

// Filename minus its extension (the stem whose case-fold is the OQ-03 key).
inline std::string stemOf(const std::string& fileName)
{
    const auto pos = fileName.find_last_of('.');
    // A leading dot with no later dot (.hidden) keeps its full name as stem.
    if (pos == std::string::npos || pos == 0)
        return fileName;
    return fileName.substr(0, pos);
}

// Lower-cased extension WITHOUT the dot ("" if none).
inline std::string extensionOf(const std::string& fileName)
{
    const auto pos = fileName.find_last_of('.');
    if (pos == std::string::npos || pos == 0)
        return {};
    return foldAscii(fileName.substr(pos + 1));
}

// Canonical format token; returns "" for unsupported extensions. The gate
// mirrors the decoder facade's supported set exactly (.aif folds to aiff).
inline std::string canonicalFormat(const std::string& lowerExt)
{
    if (lowerExt == "wav")
        return "wav";
    if (lowerExt == "aiff" || lowerExt == "aif")
        return "aiff";
    if (lowerExt == "flac")
        return "flac";
    if (lowerExt == "mp3")
        return "mp3";
    return {};
}

inline CodecClass codecClassOfFormat(const std::string& canonicalFormat)
{
    return canonicalFormat == "mp3" ? CodecClass::lossy : CodecClass::lossless;
}

// OQ-04 primary rank: lossless beats lossy; EC-AM-02 pins wav ahead of flac
// when both share a stem. Lower rank wins; unknown formats rank last.
inline int formatRank(const std::string& canonicalFormat)
{
    if (canonicalFormat == "wav")
        return 0;
    if (canonicalFormat == "flac")
        return 1;
    if (canonicalFormat == "aiff")
        return 2;
    if (canonicalFormat == "mp3")
        return 3;
    return 9;
}

// Deterministic member ordering: rank, then case-folded path, then path.
inline bool memberLess(const ScanMember& a, const ScanMember& b)
{
    const int ra = formatRank(a.format), rb = formatRank(b.format);
    if (ra != rb)
        return ra < rb;
    const std::string fa = foldAscii(a.path), fb = foldAscii(b.path);
    if (fa != fb)
        return fa < fb;
    return a.path < b.path;
}

} // namespace mm::scan
