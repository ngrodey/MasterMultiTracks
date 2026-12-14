// MM-T09 — pairing battery (spec AM REQ-AM-03): AC-AM-008 (corpus folder
// `pairing-mixed` yields one pair track, wav primary), AC-AM-010 (pair
// files never double-count — also asserted through the store's identity
// model), EC-AM-01 (duration split on corpus `pairing-mismatch`), EC-AM-02
// (three same-stem files, one track, primary = .wav), EC-AM-03 (pairMembers
// re-pair entry point), EC-AM-04 (MP3-only folder: no pairs).
//
// Corpus oracles: fixtures/pairing-mixed + fixtures/pairing-mismatch ship in
// the QA corpus (fixtures/expected/golden.json "design" fields: role/pair/
// stem state the expected pairing outcome). Golden measurement ACs stay in
// the golden stage; these are structural scan assertions (unit label).
#include "test_util.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include <juce_audio_formats/juce_audio_formats.h>

#include "mm/scan/Scan.h"
#include "mm/store/Store.h"

using namespace mm::scan;
using tst::fs::path;

namespace
{
    const path kFix{std::string{MM_FIXTURES_DIR}};

    const ScanTrack* find(const std::vector<ScanTrack>& ts, const std::string& stem)
    {
        for (const auto& t : ts)
            if (t.stem == stem)
                return &t;
        return nullptr;
    }

    bool endsWith(const std::string& s, const std::string& suffix)
    {
        return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
    }

    // Write an 8 s stereo FLAC via JUCE's writer (fixture for EC-AM-02 only —
    // the SCAN assertion is structural: does a third same-stem member pair in
    // and rank correctly?; decode fidelity itself is pinned in tests/engine
    // against externally-authored fixtures, never against our own writers).
    bool writeFlacFixture(const path& p, double seconds = 8.0, int rate = 48000)
    {
        const int n = static_cast<int>(seconds * rate);
        std::vector<float> l(static_cast<std::size_t>(n)), r(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i)
        {
            const double t = static_cast<double>(i) / rate;
            l[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(2.0 * 3.14159265358979 * 440.0 * t));
            r[static_cast<std::size_t>(i)] = static_cast<float>(0.25 * std::sin(2.0 * 3.14159265358979 * 554.0 * t));
        }

        juce::File jf(juce::String::fromUTF8(p.string().c_str()));
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream>(jf);
        auto* fos = static_cast<juce::FileOutputStream*>(stream.get());
        if (fos->failedToOpen())
            return false;
        fos->setPosition(0);
        fos->truncate();

        juce::FlacAudioFormat fmt;
        auto writer = fmt.createWriterFor(
            stream, juce::AudioFormatWriterOptions{}
                        .withSampleRate(static_cast<double>(rate))
                        .withNumChannels(2)
                        .withBitsPerSample(16));
        if (writer == nullptr)
            return false;

        const float* chans[2] = {l.data(), r.data()};
        const bool ok = writer->writeFromFloatArrays(chans, 2, n);
        writer.reset(); // flush + close (writer owns the stream)
        return ok;
    }

    ScanMember synth(const std::string& pathStr, const char* fmtName,
                     double seconds, int rate = 48000)
    {
        ScanMember m;
        m.path = pathStr;
        m.format = fmtName;
        m.codecClass = std::strcmp(fmtName, "mp3") == 0 ? CodecClass::lossy
                                                        : CodecClass::lossless;
        m.durationSeconds = seconds;
        m.sampleRate = rate;
        m.numSamples = static_cast<std::int64_t>(seconds * rate);
        m.channels = 2;
        return m;
    }
} // namespace

int main()
{
    try
    {
        // ==================================================================
        // AC-AM-008 + AC-AM-010 + EC-AM-05: corpus pairing-mixed.
        // song_a.wav+song_a.mp3 -> ONE track (wav primary); song_b.wav and
        // song_c.mp3 stay single; 4 files -> exactly 3 tracks.
        // ==================================================================
        {
            ScanOptions opts;
            opts.policy = MixedFolderPolicy::analyzeAll;
            const auto res = scanFolder((kFix / "pairing-mixed").string(), opts);

            tst::check(res.albums.size() == 1, "pairing-mixed: one album");
            if (res.albums.size() != 1)
                throw std::runtime_error("corpus missing?");
            const auto& al = res.albums.front();

            tst::check(al.albumName == "pairing-mixed", "album named after folder");
            tst::check(al.tracks.size() == 3, "AC-AM-008/-010: 4 files -> exactly 3 tracks");
            tst::check(al.memberFileCount() == 4, "pair keeps both members as ONE track's files");

            const auto* a = find(al.tracks, "song_a");
            tst::check(a != nullptr, "song_a track present");
            if (a)
            {
                tst::check(a->hasPair(), "AC-AM-008: song_a is a pair");
                tst::check(a->primary.format == "wav", "OQ-04: lossless .wav is primary");
                tst::check(endsWith(a->primary.path, "song_a.wav"), "primary path = song_a.wav");
                tst::check(a->secondary.size() == 1
                              && a->secondary[0].format == "mp3",
                          "secondary carries the mp3 member");
                tst::check(a->hasLossyMember() && a->hasLosslessMember(),
                           "pair badge source (WAV+MP3) flags both classes");
                tst::check(!a->possibleMismatchedPair, "equal-duration pair is not mismatch-flagged");
            }
            const auto* b = find(al.tracks, "song_b");
            const auto* c = find(al.tracks, "song_c");
            tst::check(b && !b->hasPair() && b->primary.format == "wav",
                       "song_b stays a single lossless track");
            tst::check(c && !c->hasPair() && c->primary.format == "mp3",
                       "analyze-all: unpaired song_c.mp3 is a normal track (EC-AM-06 input)");

            tst::check(al.failedFiles.empty() && al.ignoredFiles.empty(),
                       "AC-AM-006: clean corpus, empty failed/ignore reports");
            tst::check(al.promptDecided && al.hasMixedFormats,
                       "analyze-all outcome: decided + EC-AM-06 mixed chip true");
            tst::check(al.skippedUnpairedLossy.empty(), "analyze-all skips nothing");

            // Probe payloads: change signature + metadata for the store
            // (AM §1 file signature; feeds MM-T10 reuse path).
            if (a)
            {
                tst::check(a->primary.sizeBytes > 0 && a->primary.mtimeNs > 0,
                           "member carries (size, mtime_ns) change signature");
                tst::check(a->primary.sampleRate == 48000 && a->primary.channels == 2,
                           "member metadata (rate/channels) from facade probe");
                tst::check(std::abs(a->primary.durationSeconds - 8.0) < 0.01,
                           "member duration from container metadata");
            }

            // ---- AC-AM-010 through the store identity model (STO lane):
            // pairs never double-count once persisted: 3 tracks, 4 variants.
            const std::string dbPath = (tst::fs::temp_directory_path()
                                        / "mm_scan_store_pairing.db").string();
            {
                auto db = mm::store::Store::open(dbPath);
                mm::store::AlbumRow ar;
                ar.name = al.albumName;
                ar.folderPath = al.folderPath;
                ar.addedAtMs = 1764720000000;
                const auto albumId = db.insertAlbum(ar);
                int variantCount = 0;
                for (const auto& t : al.tracks)
                {
                    mm::store::TrackRow tr;
                    tr.albumId = albumId;
                    tr.stem = t.stem;
                    tr.displayName = t.displayName;
                    tr.addedAtMs = 1764720000000;
                    const auto trackId = db.insertTrack(tr);
                    std::vector<ScanMember> members{t.primary};
                    for (const auto& m : t.secondary)
                        members.push_back(m);
                    for (const auto& m : members)
                    {
                        mm::store::VariantRow vr;
                        vr.trackId = trackId;
                        vr.path = m.path;
                        vr.format = m.format;
                        vr.codecClass = m.codecClass == CodecClass::lossy ? "lossy" : "lossless";
                        vr.size = m.sizeBytes;
                        vr.mtimeNs = m.mtimeNs;
                        vr.durationMs = std::llround(m.durationSeconds * 1000.0);
                        vr.sampleRate = m.sampleRate;
                        vr.channels = m.channels;
                        db.upsertVariant(vr);
                        ++variantCount;
                    }
                }
                tst::check(db.tracksForAlbum(albumId).size() == 3,
                           "AC-AM-010: store holds 3 tracks for 4 pair-set files");
                tst::check(variantCount == 4, "AC-AM-010: 4 variants (one per physical file)");
                tst::check(db.variantsForStem(albumId, "song_a").size() == 2,
                           "AC-AM-010: pair shares ONE track id (2 variants, stem lookup)");
            } // Store dtor closes handles before file cleanup
            std::error_code rec;
            for (const char* suffix : {"", "-wal", "-shm"})
                tst::fs::remove(dbPath + suffix, rec);
        }

        // ==================================================================
        // EC-AM-01: corpus pairing-mismatch — stem_match.wav (6 s) vs
        // stem_match.mp3 (10 s): duration delta 4 s > 2 s => NOT a pair;
        // two separate tracks, each carrying the mismatch flag.
        // ==================================================================
        {
            const auto res = scanFolder((kFix / "pairing-mismatch").string());
            tst::check(res.albums.size() == 1, "pairing-mismatch: one album");
            if (res.albums.size() == 1)
            {
                const auto& al = res.albums.front();
                tst::check(al.tracks.size() == 2, "EC-AM-01: >2 s delta -> two separate tracks");
                bool allFlagged = !al.tracks.empty();
                bool noPairs = true;
                for (const auto& t : al.tracks)
                {
                    allFlagged = allFlagged && t.possibleMismatchedPair;
                    noPairs = noPairs && !t.hasPair();
                }
                tst::check(allFlagged, "EC-AM-01: every split track carries mismatched-pair flag");
                tst::check(noPairs, "EC-AM-01: no primary/secondary pairing across the split");
                tst::check(al.prompt.required && al.prompt.unpairedLossyPaths.size() == 1,
                           "split lossy file counts as unpaired lossy (prompt trigger)");
            }
        }

        // ==================================================================
        // EC-AM-02: three files same stem (x.wav + x.mp3 + x.flac) -> one
        // track; primary = x.wav; others secondary (rank: flac before mp3).
        // ==================================================================
        {
            tst::TempDir tmp("ecam02");
            tst::copyFile(kFix / "pairing-mixed" / "song_a.wav", tmp.path() / "x.wav");
            tst::copyFile(kFix / "pairing-mixed" / "song_a.mp3", tmp.path() / "x.mp3");
            tst::check(writeFlacFixture(tmp.path() / "x.flac"), "EC-AM-02: flac fixture written");

            const auto res = scanFolder(tmp.path().string());
            tst::check(res.albums.size() == 1, "EC-AM-02: one album");
            if (res.albums.size() == 1)
            {
                const auto& al = res.albums.front();
                tst::check(al.failedFiles.empty(), "EC-AM-02: flac probed clean");
                tst::check(al.tracks.size() == 1, "EC-AM-02: 3 same-stem files -> ONE track");
                const auto* x = find(al.tracks, "x");
                tst::check(x != nullptr && x->primary.format == "wav",
                           "EC-AM-02: primary = x.wav (OQ-04, wav ranks above flac)");
                if (x)
                {
                    tst::check(x->secondary.size() == 2, "EC-AM-02: two secondary members");
                    if (x->secondary.size() == 2)
                    {
                        tst::check(x->secondary[0].format == "flac"
                                       && x->secondary[1].format == "mp3",
                                   "secondary rank order: flac, then mp3");
                        tst::check(x->secondary[0].format == "flac"
                                       && x->secondary[0].channels == 2,
                                   "flac metadata probed through the facade");
                    }
                }
                tst::check(!al.prompt.required,
                           "EC-AM-05: all lossy paired -> no mixed prompt");
                tst::check(al.hasMixedFormats, "lossy member present -> mixed chip true");
            }
        }

        // ==================================================================
        // EC-AM-04: folder with only MP3s — no pairs, no prompt, normal scan.
        // ==================================================================
        {
            tst::TempDir tmp("ecam04");
            tst::copyFile(kFix / "pairing-mixed" / "song_a.mp3", tmp.path() / "one.mp3");
            tst::copyFile(kFix / "pairing-mixed" / "song_c.mp3", tmp.path() / "two.mp3");

            const auto res = scanFolder(tmp.path().string());
            tst::check(res.albums.size() == 1, "EC-AM-04: mp3-only folder scans");
            if (res.albums.size() == 1)
            {
                const auto& al = res.albums.front();
                tst::check(al.tracks.size() == 2, "EC-AM-04: two mp3 tracks");
                bool anyPair = false;
                for (const auto& t : al.tracks)
                    anyPair = anyPair || t.hasPair();
                tst::check(!anyPair, "EC-AM-04: no pairs in an all-mp3 folder");
                tst::check(!al.prompt.required, "EC-AM-04: no mixed prompt");
                tst::check(!al.hasMixedFormats, "EC-AM-04: no mixed-formats chip");
            }
        }

        // ==================================================================
        // EC-AM-03 (unit half): pairMembers is the standalone re-pair entry
        // point for Add Tracks; pure synthetic members, no filesystem.
        // ==================================================================
        {
            const std::vector<ScanMember> addSet{
                synth("/lib/album/a.wav", "wav", 8.0),
                synth("/lib/album/a.mp3", "mp3", 8.0),
                synth("/lib/album/a.flac", "flac", 8.0),
                synth("/lib/album/b.wav", "wav", 6.0),
                synth("/lib/album/b.mp3", "mp3", 10.0),
                synth("/lib/album/c.wav", "wav", 8.0),
                synth("/lib/album/c.mp3", "mp3", 10.0), // exactly 2 s delta: boundary -> pair
            };
            const auto tracks = pairMembers(addSet);
            tst::check(tracks.size() == 4,
                       "EC-AM-03: re-pair -> a=1, b=2 (split), c=1 (2 s boundary pairs)");
            const auto* a = find(tracks, "a");
            const auto* c = find(tracks, "c");
            tst::check(a && a->hasPair() && a->secondary.size() == 2, "a trio pairs to one track");
            tst::check(c && c->hasPair() && !c->possibleMismatchedPair,
                       "EC-AM-01 boundary: delta == 2 s is NOT > 2 s -> pair");
            int bFlags = 0, bTracks = 0;
            for (const auto& t : tracks)
                if (t.stem == "b")
                {
                    ++bTracks;
                    if (t.possibleMismatchedPair)
                        ++bFlags;
                }
            tst::check(bTracks == 2 && bFlags == 2, "b splits into 2 flagged tracks");
        }
    }
    catch (const std::exception& e)
    {
        std::printf("FAIL exception: %s\n", e.what());
        ++tst::failures;
    }

    tst::done("scan-pairing");
    return tst::failures > 127 ? 127 : tst::failures;
}
