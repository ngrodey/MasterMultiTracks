// MM-T09 — mixed lossy/lossless prompt battery (spec AM REQ-AM-04, OQ-05):
// AC-AM-011 outcome semantics at scan level (prompt payload before any
// measurement; each option produces its stated outcome), EC-AM-05 (all lossy
// paired -> no prompt), EC-AM-06 (analyze-all -> persistent mixed chip),
// OQ-05 persistence surface (per-folder policy map). Corpus oracle:
// fixtures/pairing-mixed (song_c.mp3 = "unpaired lossy (mixed-folder prompt
// trigger, OQ-05)" per fixtures/expected/golden.json design fields).
#include "test_util.h"

#include <algorithm>
#include <stdexcept>
#include <string>

#include "mm/scan/Scan.h"

using namespace mm::scan;
using tst::fs::path;

namespace
{
    const path kFix{std::string{MM_FIXTURES_DIR}};

    bool endsWith(const std::string& s, const std::string& suffix)
    {
        return s.size() >= suffix.size()
            && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
    }
} // namespace

int main()
{
    try
    {
        // ==================================================================
        // Ask (default) on the mixed corpus folder: prompt payload present,
        // NOT yet decided; unpaired lossy list names exactly song_c.mp3;
        // canonical message states the MP3-louder fact (AC-AM-012 copy).
        // ==================================================================
        ScannedAlbum album;
        {
            const auto res = scanFolder((kFix / "pairing-mixed").string());
            tst::check(res.albums.size() == 1, "mixed corpus: one album");
            if (res.albums.size() != 1)
                throw std::runtime_error("corpus missing?");
            album = res.albums.front();

            tst::check(album.prompt.required, "OQ-05 trigger fires on pairing-mixed");
            tst::check(!album.promptDecided, "ask: prompt NOT decided (AC-AM-011 ordering)");
            tst::check(album.prompt.unpairedLossyPaths.size() == 1
                           && endsWith(album.prompt.unpairedLossyPaths[0], "song_c.mp3"),
                       "unpaired lossy list = exactly song_c.mp3 (song_a.mp3 is paired)");
            tst::check(album.prompt.optionIds.size() == 3
                           && album.prompt.optionIds[0] == kMixedFolderOptionAnalyzeAll
                           && album.prompt.optionIds[1] == kMixedFolderOptionLosslessOnly
                           && album.prompt.optionIds[2] == kMixedFolderOptionCancel,
                       "payload carries Analyze all / Lossless only / Cancel (OQ-05)");
            tst::check(album.prompt.message.find("louder") != std::string::npos,
                       "AC-AM-012 copy: message states MP3s can meter louder");
            tst::check(album.tracks.size() == 3,
                       "ask keeps candidate-complete set (UI decides before measuring)");
        }

        // ---- option A: "Analyze all" -> unpaired MP3s are normal tracks,
        // album keeps mixed chip (EC-AM-06). --------------------------------
        {
            auto a2 = album;
            applyMixedPolicy(a2, MixedFolderPolicy::analyzeAll);
            tst::check(a2.tracks.size() == 3, "AC-AM-011: analyze-all -> 3 normal tracks");
            tst::check(a2.skippedUnpairedLossy.empty(), "analyze-all skips nothing");
            tst::check(a2.promptDecided && a2.policyApplied == MixedFolderPolicy::analyzeAll,
                       "analyze-all marks decision");
            tst::check(a2.hasMixedFormats, "EC-AM-06: persistent mixed-formats chip true");
        }

        // ---- option B: "Lossless only" -> skip unpaired lossy, list them.
        {
            auto a3 = album;
            applyMixedPolicy(a3, MixedFolderPolicy::losslessOnly);
            tst::check(a3.tracks.size() == 2, "AC-AM-011: lossless-only -> 2 tracks");
            tst::check(a3.skippedUnpairedLossy.size() == 1
                           && endsWith(a3.skippedUnpairedLossy[0].path, "song_c.mp3"),
                       "skipped list carries exactly the unpaired lossy file");
            const bool pairKept = std::any_of(a3.tracks.begin(), a3.tracks.end(),
                                              [](const ScanTrack& t)
                                              { return t.stem == "song_a" && t.hasPair(); });
            tst::check(pairKept, "lossless-only keeps the PAIR (paired mp3 not skipped)");
            tst::check(a3.promptDecided, "lossless-only marks decision");
            tst::check(a3.hasMixedFormats,
                       "mixed chip stays true: a lossy pair member remains in the set");
        }

        // ---- per-folder persisted policy (OQ-05 "choice persists per album").
        {
            ScanOptions opts; // default ask, but folder override persisted
            opts.policyByFolder[folderPolicyKey((kFix / "pairing-mixed").string())] =
                MixedFolderPolicy::losslessOnly;
            const auto res = scanFolder((kFix / "pairing-mixed").string(), opts);
            tst::check(res.albums.size() == 1
                           && res.albums[0].tracks.size() == 2
                           && res.albums[0].policyApplied == MixedFolderPolicy::losslessOnly,
                       "policyByFolder applies the persisted per-album choice");
        }

        // ==================================================================
        // EC-AM-05: every lossy file is paired -> no prompt (folder has both
        // classes but no unpaired lossy file).
        // ==================================================================
        {
            tst::TempDir tmp("ecam05");
            tst::copyFile(kFix / "pairing-mixed" / "song_a.wav", tmp.path() / "song_a.wav");
            tst::copyFile(kFix / "pairing-mixed" / "song_a.mp3", tmp.path() / "song_a.mp3");

            const auto res = scanFolder(tmp.path().string());
            tst::check(res.albums.size() == 1, "EC-AM-05: album found");
            if (res.albums.size() == 1)
            {
                const auto& al = res.albums.front();
                tst::check(!al.prompt.required, "EC-AM-05: all lossy paired -> no prompt");
                tst::check(al.prompt.unpairedLossyPaths.empty(), "no unpaired lossy files");
                tst::check(al.promptDecided, "ask with no prompt needed => decided");
                tst::check(al.tracks.size() == 1 && al.tracks[0].hasPair(),
                           "pair collapses to one track");
                tst::check(al.hasMixedFormats, "lossy member present -> chip true");
            }
        }

        // ==================================================================
        // All-lossless album (corpus album-loud-quiet-12): 12 tracks, never
        // prompted, no failed/ignored entries.
        // ==================================================================
        {
            const auto res = scanFolder((kFix / "album-loud-quiet-12").string());
            tst::check(res.albums.size() == 1, "album-loud-quiet-12: one album");
            if (res.albums.size() == 1)
            {
                const auto& al = res.albums.front();
                tst::check(al.tracks.size() == 12, "12 tracks (AC-AM-010 count, no doubling)");
                tst::check(al.memberFileCount() == 12, "one member per track");
                tst::check(!al.prompt.required && !al.hasMixedFormats,
                           "lossless-only album: never prompted, never mixed");
                tst::check(al.failedFiles.empty() && al.ignoredFiles.empty(),
                           "clean corpus reports");
            }
        }

        // ==================================================================
        // Streaming hook (AC-AM-001 substrate): onAlbum fires per album in
        // output order with a finalized track set.
        // ==================================================================
        {
            ScanOptions opts;
            int callbacks = 0;
            std::size_t firstTracks = 0;
            opts.onAlbum = [&](const ScannedAlbum& a)
            {
                ++callbacks;
                if (callbacks == 1)
                    firstTracks = a.tracks.size();
            };
            scanFolder((kFix / "album-loud-quiet-12").string(), opts);
            tst::check(callbacks == 1 && firstTracks == 12,
                       "onAlbum streams finalized albums");
        }
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL exception: %s\n", e.what());
        ++tst::failures;
    }

    tst::done("scan-mixed");
    return tst::failures > 127 ? 127 : tst::failures;
}
