// MM-T09 — discography recursion + ignore/failed report battery (spec AM
// REQ-AM-01/AC-AM-003 recursive album discovery; AC-AM-006 ignore semantics
// + failed-files report; PLAN §5 card "ignore/failed report"). Structural
// scan units (unit label); the e2e drop flow closes in MM-T11.
#include "test_util.h"

#include <stdexcept>
#include <string>
#include <vector>

#include "mm/decoder/AudioFile.h"
#include "mm/scan/Scan.h"

using namespace mm::scan;
using tst::fs::path;

namespace
{
    const path kFix{std::string{MM_FIXTURES_DIR}};
    const path kMixed = kFix / "pairing-mixed";

    const ScannedAlbum* albumNamed(const ScanResult& r, const std::string& name)
    {
        for (const auto& a : r.albums)
            if (a.albumName == name)
                return &a;
        return nullptr;
    }

    bool containsFold(const std::vector<std::string>& v, const std::string& leaf)
    {
        for (const auto& s : v)
        {
            const auto pos = s.find_last_of("/\\");
            const std::string name = pos == std::string::npos ? s : s.substr(pos + 1);
            std::string foldName;
            for (char c : name)
                foldName.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c);
            if (foldName == leaf)
                return true;
        }
        return false;
    }
} // namespace

int main()
{
    try
    {
        // ==================================================================
        // AC-AM-003: recursive discography. Every sub-folder with >= 1
        // supported audio file becomes its OWN album (spec-literal, incl.
        // nested albums); audio-less folders are not albums.
        // ==================================================================
        {
            tst::TempDir tmp("disco");
            const path root = tmp.path() / "Discography";
            tst::fs::create_directories(root / "Album One" / "nested");
            tst::fs::create_directories(root / "Empty");

            tst::copyFile(kMixed / "song_a.wav", root / "Album One" / "song_a.wav");
            tst::copyFile(kMixed / "song_b.wav", root / "Album One" / "song_b.wav");
            tst::writeJunkFile(root / "Album One" / "notes.txt");  // ignored
            tst::copyFile(kMixed / "song_a.mp3", root / "Album One" / "extra.ogg"); // ignored by ext
            tst::copyFile(kMixed / "song_a.wav", root / "Album One" / "nested" / "deep.wav");
            tst::copyFile(kMixed / "song_c.mp3", root / "Album Two.mp3s" / "only.mp3");
            // "Empty" holds no files at all.

            const auto res = scanFolder(root.string());
            tst::check(res.rootPath == root.string(), "root path echoed");
            tst::check(res.albums.size() == 3, "AC-AM-003: three audio folders -> three albums");

            const auto* one = albumNamed(res, "Album One");
            const auto* nested = albumNamed(res, "nested");
            const auto* two = albumNamed(res, "Album Two.mp3s");
            tst::check(one && one->tracks.size() == 2, "Album One: 2 tracks");
            tst::check(nested && nested->tracks.size() == 1,
                       "AC-AM-003: nested audio folder is its own album");
            tst::check(two && two->tracks.size() == 1 && two->tracks[0].primary.format == "mp3",
                       "folder named like a file ('Album Two.mp3s') still albums correctly");
            tst::check(albumNamed(res, "Empty") == nullptr, "audio-less folder: no album");

            // Album ordering deterministic (case-folded path).
            if (res.albums.size() == 3)
            {
                tst::check(res.albums[0].albumName == "Album One"
                               && res.albums[1].albumName == "nested"
                               && res.albums[2].albumName == "Album Two.mp3s",
                           "albums sorted by case-folded folder path");
            }

            // AC-AM-006 ignore semantics: .txt/.ogg NOT listed, NOT counted;
            // card's ignore report lists them for diagnostics only.
            if (one)
            {
                tst::check(containsFold(one->ignoredFiles, "notes.txt")
                               && containsFold(one->ignoredFiles, "extra.ogg"),
                           "ignore report lists unsupported-extension files");
                bool listedAsTrack = false;
                for (const auto& t : one->tracks)
                    if (t.stem == "notes" || t.stem == "extra")
                        listedAsTrack = true;
                tst::check(!listedAsTrack, "AC-AM-006: ignored files never become tracks");
                tst::check(one->failedFiles.empty(),
                           "unsupported extension is an IGNORE, not a decode failure");
            }
            tst::check(res.ignoredFileCount == 2, "ignore total excludes audio-less folder noise");
        }

        // ==================================================================
        // AC-AM-006 failed-files report: supported extension, decode fails.
        // ==================================================================
        {
            tst::TempDir tmp("failed");
            tst::writeJunkFile(tmp.path() / "broken.wav");           // corruptFile
            tst::writeHeaderOnlyWav(tmp.path() / "surround.wav", 6, 48000); // tooManyChannels
            tst::copyFile(kMixed / "song_a.wav", tmp.path() / "good.wav");

            const auto res = scanFolder(tmp.path().string());
            tst::check(res.albums.size() == 1, "failed-report: album exists");
            if (res.albums.size() == 1)
            {
                const auto& al = res.albums.front();
                tst::check(al.tracks.size() == 1 && al.tracks[0].stem == "good",
                           "AC-AM-006: decodable file becomes a track");
                tst::check(al.failedFiles.size() == 2, "AC-AM-006: failed report has both files");
                if (al.failedFiles.size() == 2)
                {
                    bool corrupt = false, tooMany = false;
                    for (const auto& f : al.failedFiles)
                    {
                        if (!f.message.empty())
                        {
                            // structured message present
                        }
                        else
                        {
                            tst::check(false, "failed entry carries a message");
                        }
                        if (containsFold({f.path}, "broken.wav")
                            && f.code == mm::decoder::DecodeErrorCode::corruptFile)
                            corrupt = true;
                        if (containsFold({f.path}, "surround.wav")
                            && f.code == mm::decoder::DecodeErrorCode::tooManyChannels)
                            tooMany = true;
                    }
                    tst::check(corrupt, "corrupt .wav -> structured corruptFile entry");
                    tst::check(tooMany, ">2ch .wav -> structured tooManyChannels entry (AM §4)");
                }
                tst::check(al.ignoredFiles.empty(), "no ignores in a pure-audio folder");
            }
        }

        // ==================================================================
        // Case-insensitive gate: .WAV (uppercase extension) is supported.
        // ==================================================================
        {
            tst::TempDir tmp("extcase");
            tst::copyFile(kMixed / "song_a.wav", tmp.path() / "SONG.WAV");
            const auto res = scanFolder(tmp.path().string());
            tst::check(res.albums.size() == 1 && res.albums[0].tracks.size() == 1
                           && res.albums[0].tracks[0].stem == "SONG",
                       "AC-AM-006 gate is extension-case-insensitive");
        }

        // ==================================================================
        // Non-recursive mode: only the root folder is enumerated.
        // ==================================================================
        {
            tst::TempDir tmp("flat");
            tst::fs::create_directories(tmp.path() / "Sub");
            tst::copyFile(kMixed / "song_a.wav", tmp.path() / "top.wav");
            tst::copyFile(kMixed / "song_a.wav", tmp.path() / "Sub" / "deep.wav");

            ScanOptions opts;
            opts.recursive = false;
            const auto res = scanFolder(tmp.path().string(), opts);
            tst::check(res.albums.size() == 1 && res.albums[0].tracks.size() == 1,
                       "recursive=false: sub-folder not enumerated");
        }

        // ==================================================================
        // Missing root: structured empty result, no throw.
        // ==================================================================
        {
            const auto missing = (tst::fs::temp_directory_path()
                                  / "mm_scan_missing_root_xyz_not_here").string();
            const auto res = scanFolder(missing);
            tst::check(res.albums.empty() && res.unreadableFolders.size() == 1,
                       "missing root reported, never throws");
        }
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL exception: %s\n", e.what());
        ++tst::failures;
    }

    tst::done("scan-discography");
    return tst::failures > 127 ? 127 : tst::failures;
}
