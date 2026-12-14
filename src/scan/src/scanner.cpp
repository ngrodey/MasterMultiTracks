// src/scan — folder enumeration + extension filter + metadata probe + album
// assembly (spec AM REQ-AM-01 entry points, AC-AM-003 recursive discography,
// AC-AM-006 ignore/failed reports). Pairing/policy logic lives in pairing.cpp.
#include "detail.h"

#include <algorithm>
#include <chrono>
#include <system_error>

#if !defined(_WIN32)
#include <sys/stat.h>
#endif

namespace mm::scan
{
namespace
{
    // (size, mtime) change signature inputs (AM §1 "file change signature").
    // mtimeNs is Unix-epoch nanoseconds. MSVC STL 14.35 (the pinned toolchain,
    // toolchain-probe.md) has no file_clock::to_sys; its _File_time_clock is
    // FILETIME-based UTC (epoch 1601-01-01, 100 ns ticks), so shift by the
    // exact 1601->1970 epoch delta. Non-Windows: use to_sys when the library
    // provides it, else file_clock is already POSIX-epoch. Pure input data —
    // never a wall-clock read (engine purity).
    inline constexpr std::int64_t kFileTimeEpochShiftNs = 11644473600000000000LL; // 369 years

    std::int64_t mtimeNsOf(const fs::path& p)
    {
#if defined(_WIN32)
        std::error_code ec;
        const auto lwt = fs::last_write_time(p, ec);
        if (ec)
            return 0;
        const auto raw = std::chrono::duration_cast<std::chrono::nanoseconds>(
                             lwt.time_since_epoch())
                             .count();
        return raw - kFileTimeEpochShiftNs;
#else
        struct stat st{};
        if (::stat(p.c_str(), &st) != 0)
            return 0;
    #if defined(__APPLE__)
        return static_cast<std::int64_t>(st.st_mtimespec.tv_sec) * 1000000000LL
               + static_cast<std::int64_t>(st.st_mtimespec.tv_nsec);
    #else
        return static_cast<std::int64_t>(st.st_mtim.tv_sec) * 1000000000LL
               + static_cast<std::int64_t>(st.st_mtim.tv_nsec);
    #endif
#endif
    }

    void statInto(const fs::path& p, ScanMember& m)
    {
        std::error_code ec;
        const auto size = fs::file_size(p, ec);
        m.sizeBytes = ec ? 0 : static_cast<std::int64_t>(size);
        m.mtimeNs = mtimeNsOf(p);
    }

    std::vector<fs::path> collectFolders(const fs::path& root, bool recursive)
    {
        std::vector<fs::path> dirs;
        std::error_code ec;
        if (!fs::is_directory(root, ec))
            return dirs; // caller reports via unreadableFolders

        dirs.push_back(root);
        if (!recursive)
            return dirs;

        // Default (no follow_directory_symlink) protects against link loops.
        // Note: increment(ec) does NOT set ec at normal iteration end on MSVC —
        // compare against end() instead of dereferencing blindly.
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
        if (ec)
            return dirs;
        const fs::recursive_directory_iterator end{};
        while (it != end)
        {
            const auto& e = *it;
            std::error_code eec;
            if (e.is_directory(eec) && !eec)
                dirs.push_back(e.path());
            it.increment(ec);
            if (ec)
                break;
        }
        return dirs;
    }
} // namespace

bool probeFile(decoder::AudioFormatManager& mgr, const std::string& utf8Path,
               ScanMember& out, ScanFailure* failure)
{
    out = {};
    const std::string name = splitPath(utf8Path).second;

    // Extension gate (AC-AM-006): the scan lane filters listings with the
    // facade's own supported set, so unsupported files never reach decode.
    if (!decoder::AudioFormatManager::isSupportedExtension(name))
    {
        if (failure)
        {
            failure->path = utf8Path;
            failure->code = decoder::DecodeErrorCode::unsupportedFormat;
            failure->message = "unsupported extension";
        }
        return false;
    }

    decoder::AudioFile file;
    decoder::DecodeError err;
    if (!mgr.open(utf8Path, file, &err))
    {
        if (failure)
        {
            failure->path = utf8Path;
            failure->code = err.code;
            failure->message = err.message;
        }
        return false;
    }

    const auto& info = file.info();
    out.path = utf8Path;
    out.format = canonicalFormat(extensionOf(name)); // canonical token (.aif -> aiff)
    out.codecClass = codecClassOfFormat(out.format);
    out.sampleRate = static_cast<std::int64_t>(info.sampleRate);
    out.numSamples = info.numSamples;
    out.durationSeconds = info.durationSeconds();
    out.channels = info.channels;
    out.sampleRateOutsideMvp = info.sampleRateOutsideMvp();
    statInto(utf8ToPath(utf8Path), out);
    return true;
}

ScanResult scanFolder(const std::string& utf8Root, const ScanOptions& options)
{
    ScanResult result;
    result.rootPath = utf8Root;

    const fs::path root = utf8ToPath(utf8Root);
    auto dirs = collectFolders(root, options.recursive);
    std::error_code rootEc;
    if (dirs.empty() && !fs::is_directory(root, rootEc))
    {
        result.unreadableFolders.push_back(utf8Root);
        return result;
    }

    // Deterministic album order: case-folded path, then exact.
    std::sort(dirs.begin(), dirs.end(),
              [](const fs::path& a, const fs::path& b)
              {
                  const std::string fa = foldAscii(pathToUtf8(a)), fb = foldAscii(pathToUtf8(b));
                  if (fa != fb)
                      return fa < fb;
                  return a < b;
              });

    decoder::AudioFormatManager mgr;

    for (const auto& dir : dirs)
    {
        std::vector<ScanMember> members;
        std::vector<ScanFailure> failures;
        std::vector<std::string> ignored;

        std::error_code dec;
        for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, dec), end;
             it != end; it.increment(dec))
        {
            std::error_code eec;
            if (!it->is_regular_file(eec) || eec)
                continue; // sub-folders handled by recursion; special files skipped

            const std::string name = pathToUtf8(it->path().filename());
            const std::string utf8Path = pathToUtf8(it->path());

            // AC-AM-006: unsupported extension => ignored (not listed, not
            // counted as audio; kept only in the diagnostic ignore report).
            if (!decoder::AudioFormatManager::isSupportedExtension(name))
            {
                ignored.push_back(utf8Path);
                continue;
            }

            ScanMember m;
            ScanFailure f;
            if (probeFile(mgr, utf8Path, m, &f))
                members.push_back(std::move(m));
            else
                failures.push_back(std::move(f)); // supported ext but failed probe
        }

        // AC-AM-003: a folder becomes an album only if it holds >= 1
        // supported audio file (extension-gated; even if probing failed).
        if (members.empty() && failures.empty())
            continue;

        std::sort(members.begin(), members.end(), memberLess);

        ScannedAlbum album;
        album.folderPath = pathToUtf8(dir);
        album.albumName = pathToUtf8(dir.filename());
        album.tracks = pairMembers(members);          // OQ-03/-04, EC-AM-01/02
        album.prompt = evaluateMixedFolder(album.tracks); // OQ-05, EC-AM-04/05

        std::sort(failures.begin(), failures.end(),
                  [](const ScanFailure& a, const ScanFailure& b)
                  { return foldAscii(a.path) < foldAscii(b.path); });
        std::sort(ignored.begin(), ignored.end(),
                  [](const std::string& a, const std::string& b)
                  { return foldAscii(a) < foldAscii(b); });
        album.failedFiles = std::move(failures);
        album.ignoredFiles = std::move(ignored);

        // Per-folder persisted choice wins over the scan-wide default (OQ-05
        // "choice persists per album").
        const auto it = options.policyByFolder.find(folderPolicyKey(album.folderPath));
        const MixedFolderPolicy policy =
            it != options.policyByFolder.end() ? it->second : options.policy;
        applyMixedPolicy(album, policy);

        result.ignoredFileCount += static_cast<int>(album.ignoredFiles.size());
        result.albums.push_back(std::move(album));

        if (options.onAlbum)
            options.onAlbum(result.albums.back()); // AC-AM-001 streaming hook
    }

    return result;
}

} // namespace mm::scan
