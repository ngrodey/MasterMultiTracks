// tests/scan — MM-T10 incremental Refresh service unit suite (AC-AM-024,
// AC-AM-025, EC-AM-07, EC-AM-08, EC-AM-10, REQ-WF-05, ADR-0003 series round-trip).
#include "mm/engine/AnalyzeTrack.h"
#include "mm/scan/RefreshService.h"
#include "mm/scan/Scan.h"
#include "mm/store/Store.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifndef MM_FIXTURES_DIR
#error "MM_FIXTURES_DIR must be defined by CMake"
#endif

namespace fs = std::filesystem;

namespace
{
int g_failures = 0;

void check(bool ok, const std::string& msg)
{
    if (!ok)
    {
        ++g_failures;
        std::printf("FAIL: %s\n", msg.c_str());
    }
}

std::string toUtf8(const fs::path& p)
{
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}
} // namespace

int main()
{
    const fs::path fixtures = fs::u8path(MM_FIXTURES_DIR);
    const fs::path tempRoot = fs::temp_directory_path() / "mm_t10_refresh_test";
    std::error_code ec;
    fs::remove_all(tempRoot, ec);
    fs::create_directories(tempRoot / "album_a", ec);
    fs::create_directories(tempRoot / "album_extra", ec);

    // Copy 4 fixture WAVs into album_a for fast, self-contained mutation tests.
    const std::vector<std::string> baseTracks = {
        "track_01.wav", "track_02.wav", "track_05.wav", "track_12.wav"
    };
    for (const auto& name : baseTracks)
        fs::copy_file(fixtures / "album-loud-quiet-12" / name, tempRoot / "album_a" / name, ec);
    fs::copy_file(fixtures / "audio" / "pink_-20lu_stereo.wav", tempRoot / "album_extra" / "extra_pink.wav", ec);

    auto store = mm::store::Store::open(":memory:");

    // 1. Cold scan + initial analyze
    mm::scan::ScanOptions sopts;
    sopts.recursive = false;
    sopts.policy = mm::scan::MixedFolderPolicy::analyzeAll;
    const auto sr1 = mm::scan::scanFolder(toUtf8(tempRoot / "album_a"), sopts);
    check(sr1.albums.size() == 1, "scanned 1 album");
    if (sr1.albums.empty())
        return 1;

    int progressEvents = 0;
    int readyTracks = 0;
    mm::scan::RefreshOptions ropts;
    ropts.workerThreads = 2;
    ropts.nowMs = 1000;
    ropts.trigger = "initial";
    ropts.onProgress = [&](const mm::scan::RefreshProgress&) { ++progressEvents; };
    ropts.onTrackReady = [&](std::int64_t) { ++readyTracks; };

    const auto r1 = mm::scan::analyzeOrRefreshAlbum(store, sr1.albums[0], ropts);
    check(r1.status == "done", "run 1 done");
    check(r1.measured == 4 && r1.reused == 0 && r1.failed == 0,
          "run 1 measured=4 reused=0 failed=0");
    check(progressEvents == 4 && readyTracks == 4, "progress and track-ready fired 4 times");

    const auto acc1 = store.accountingForRun(r1.runId);
    check(acc1.size() == 4, "4 immutable accounting rows written (AM §6)");

    const auto tracks1 = store.tracksForAlbum(r1.albumId);
    check(tracks1.size() == 4, "4 tracks persisted");

    // Capture exact bit values from run 1 + verify SeriesRow round-trip -> zero-decode trim
    std::vector<double> run1Integrated;
    for (const auto& t : tracks1)
    {
        const auto m = store.latestOkMeasurement(t.id);
        check(m.has_value(), "track has ok measurement");
        if (m.has_value())
        {
            run1Integrated.push_back(m->integratedLufs);
            const auto ser = store.readSeries(m->id);
            check(ser.has_value(), "series row stored");
            if (ser.has_value())
            {
                check(!ser->wavePeak.empty() && !ser->waveRms.empty(), "waveform buckets stored");
                check(ser->spectrumFrames.size() == 256, "256-bin log spectrum stored");
                check(ser->bandFrames.size() == 5, "5-band frames stored");

                const auto recon = mm::scan::seriesRowToBundle(*m, *ser);
                const auto trimmed = mm::engine::analysis::analyzeTrimmedFromSeries(
                    recon, 0, recon.measuredFrames, "roundtrip");
                check(trimmed.ok, "seriesRowToBundle -> analyzeTrimmedFromSeries ok");
                check(std::fabs(trimmed.loudness.integratedLufs - m->integratedLufs) <= 0.15,
                      "reconstructed regate matches stored integrated");
            }
        }
    }

    // 2. Warm refresh (AC-AM-024 / AC-AM-025): 0 re-measures, 4 reused, bit-identical
    mm::scan::RefreshOptions r2opts;
    r2opts.nowMs = 2000;
    const auto r2 = mm::scan::refreshAlbumFromDisk(store, r1.albumId, r2opts);
    check(r2.status == "done", "warm refresh done");
    check(r2.measured == 0 && r2.reused == 4 && r2.failed == 0,
          "AC-AM-024: warm refresh re-measured 0, reused 4");
    for (std::size_t i = 0; i < tracks1.size(); ++i)
    {
        const auto m2 = store.latestOkMeasurement(tracks1[i].id);
        check(m2.has_value() && m2->integratedLufs == run1Integrated[i],
              "AC-AM-025: unchanged measurement byte-identical after refresh");
    }

    // 3. Replace 1 file with different content (EC-AM-08) -> exactly 1 re-measure
    fs::copy_file(fixtures / "audio" / "sine_1khz_-20dbfs_mono.wav",
                  tempRoot / "album_a" / "track_02.wav",
                  fs::copy_options::overwrite_existing, ec);
    mm::scan::RefreshOptions r3opts;
    r3opts.nowMs = 3000;
    const auto r3 = mm::scan::refreshAlbumFromDisk(store, r1.albumId, r3opts);
    check(r3.measured == 1 && r3.reused == 3 && r3.failed == 0,
          "EC-AM-08: 1 changed file -> measured=1, reused=3");

    const auto diff = store.measurementDiff(r1.albumId, r2.runId, r3.runId);
    int changedCount = 0;
    for (const auto& d : diff)
    {
        if (d.before && d.after && std::fabs(d.before->integratedLufs - d.after->integratedLufs) > 0.01)
            ++changedCount;
    }
    check(changedCount == 1, "run diff shows delta for the 1 changed track only");

    // 4. Delete 1 file (EC-AM-07) -> marked missing, history preserved
    fs::remove(tempRoot / "album_a" / "track_12.wav", ec);
    mm::scan::RefreshOptions r4opts;
    r4opts.nowMs = 4000;
    const auto r4 = mm::scan::refreshAlbumFromDisk(store, r1.albumId, r4opts);
    check(r4.missingTrackIds.size() == 1, "EC-AM-07: deleted track reported in missingTrackIds");
    check(r4.measured == 0 && r4.reused == 3, "remaining 3 tracks reused");
    const auto histMissing = store.measurementHistory(r4.missingTrackIds[0]);
    check(histMissing.size() >= 3, "missing track retains full measurement history");

    // 5. Add Tracks from another folder (REQ-WF-05)
    mm::scan::RefreshOptions r5opts;
    r5opts.nowMs = 5000;
    const auto r5 = mm::scan::addTracksToAlbum(
        store, r1.albumId, { toUtf8(tempRoot / "album_extra" / "extra_pink.wav") }, r5opts);
    check(r5.measured == 1 && r5.failed == 0, "Add Tracks measured 1 new file");
    check(store.tracksForAlbum(r1.albumId).size() == 5, "album now has 5 tracks");

    // 6. Concurrent refresh serialization (EC-AM-10)
    mm::scan::RefreshCoordinator coord;
    std::atomic<int> concurrent{ 0 };
    std::atomic<int> maxConcurrent{ 0 };
    auto runTask = [&]()
    {
        coord.runSerialized(store, r1.albumId, [&]()
        {
            const int c = concurrent.fetch_add(1) + 1;
            int prev = maxConcurrent.load();
            while (c > prev && !maxConcurrent.compare_exchange_weak(prev, c)) {}
            std::this_thread::sleep_for(std::chrono::milliseconds(40));
            concurrent.fetch_sub(1);
            return mm::scan::RefreshResult{};
        });
    };
    std::thread t1(runTask);
    std::thread t2(runTask);
    t1.join();
    t2.join();
    check(maxConcurrent.load() == 1, "EC-AM-10: concurrent refresh serialized (maxConcurrent == 1)");

    fs::remove_all(tempRoot, ec);
    if (g_failures == 0)
    {
        std::printf("PASS: scan-refresh-service (all M1/T10 checks green)\n");
        return 0;
    }
    std::printf("%d failure(s)\n", g_failures);
    return 1;
}
