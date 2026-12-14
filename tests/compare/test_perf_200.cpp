// tests/e2e/test_perf_200.cpp — MM-T34 200-track performance & memory guard
// (AC-AM-004, AC-AM-024: 200-track warm refresh with 1 changed file < 2 s;
// NFR-1 cold parallel throughput; NFR-3 peak RSS < 1.5 GB).
#include "mm/scan/RefreshService.h"
#include "mm/scan/Scan.h"
#include "mm/store/Store.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <sys/resource.h>
#endif

#ifndef MM_FIXTURES_DIR
#error "MM_FIXTURES_DIR must be defined by CMake"
#endif

namespace fs = std::filesystem;

namespace
{
std::string toUtf8(const fs::path& p)
{
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

double peakRssMb()
{
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        return static_cast<double>(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0);
#elif defined(__APPLE__)
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                  reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
        return static_cast<double>(info.resident_size_max) / (1024.0 * 1024.0);
#elif defined(__linux__)
    struct rusage ru{};
    if (getrusage(RUSAGE_SELF, &ru) == 0)
        return static_cast<double>(ru.ru_maxrss) / 1024.0; // KiB on Linux -> MiB
#endif
    return 0.0;
}
} // namespace

int main()
{
    const fs::path fixtures = fs::path(
        std::u8string(reinterpret_cast<const char8_t*>(MM_FIXTURES_DIR)));
    const fs::path tempDir = fs::temp_directory_path() / "mm_t34_perf_200";
    std::error_code ec;
    fs::remove_all(tempDir, ec);
    fs::create_directories(tempDir, ec);

    // Create a 200-track album folder by cycling the 12 golden WAV tracks.
    constexpr int kTrackCount = 200;
    for (int i = 0; i < kTrackCount; ++i)
    {
        char srcName[32], dstName[32];
        std::snprintf(srcName, sizeof(srcName), "track_%02d.wav", (i % 12) + 1);
        std::snprintf(dstName, sizeof(dstName), "perf_%03d.wav", i + 1);
        fs::copy_file(fixtures / "album-loud-quiet-12" / srcName, tempDir / dstName, ec);
    }

    auto store = mm::store::Store::open(toUtf8(tempDir / "perf.db"));

    // 1. Cold 200-track scan + parallel analysis
    const auto tColdStart = std::chrono::steady_clock::now();
    mm::scan::ScanOptions sopts;
    sopts.recursive = false;
    sopts.policy = mm::scan::MixedFolderPolicy::analyzeAll;
    const auto sr = mm::scan::scanFolder(toUtf8(tempDir), sopts);
    if (sr.albums.size() != 1 || sr.albums[0].tracks.size() != kTrackCount)
    {
        std::printf("FAIL: expected 200 tracks scanned, got %zu\n",
                    sr.albums.empty() ? 0 : sr.albums[0].tracks.size());
        return 1;
    }

    mm::scan::RefreshOptions ropts;
    ropts.computeSpectrum = true;
    const auto coldRes = mm::scan::analyzeOrRefreshAlbum(store, sr.albums[0], ropts);
    const double coldSec = std::chrono::duration<double>(
                               std::chrono::steady_clock::now() - tColdStart)
                               .count();

    if (coldRes.measured != kTrackCount || coldRes.failed != 0)
    {
        std::printf("FAIL: cold 200-track measured=%d failed=%d\n", coldRes.measured, coldRes.failed);
        return 1;
    }

    // 2. AC-AM-024: Modify 1 file out of 200 -> refresh must re-measure 1, reuse 199, < 2.0 s
    fs::copy_file(fixtures / "audio" / "pink_-20lu_stereo.wav",
                  tempDir / "perf_001.wav",
                  fs::copy_options::overwrite_existing, ec);

    const auto tWarmStart = std::chrono::steady_clock::now();
    const auto warmRes = mm::scan::refreshAlbumFromDisk(store, coldRes.albumId, ropts);
    const double warmSec = std::chrono::duration<double>(
                               std::chrono::steady_clock::now() - tWarmStart)
                               .count();

    const double rssMb = peakRssMb();
    std::printf("[MM-T34 PERF] 200 tracks cold=%.2fs | warm(1 changed)=%.2fs (M=%d R=%d) | peakRSS=%.1f MB\n",
                coldSec, warmSec, warmRes.measured, warmRes.reused, rssMb);

    int failures = 0;
    if (warmRes.measured != 1 || warmRes.reused != kTrackCount - 1)
    {
        std::printf("FAIL: AC-AM-024 expected measured=1 reused=199, got M=%d R=%d\n",
                    warmRes.measured, warmRes.reused);
        ++failures;
    }
    if (warmSec > 2.0)
    {
        std::printf("FAIL: AC-AM-024 warm refresh %.2fs > 2.0s budget\n", warmSec);
        ++failures;
    }
    const double coldBudgetSec = (std::getenv("CI") != nullptr) ? 180.0 : 90.0;
    if (coldSec > coldBudgetSec)
    {
        std::printf("FAIL: NFR-1 cold 200-track %.2fs > %.1fs budget\n", coldSec, coldBudgetSec);
        ++failures;
    }
    if (rssMb > 1536.0)
    {
        std::printf("FAIL: NFR-3 peak RSS %.1f MB > 1536 MB budget\n", rssMb);
        ++failures;
    }

    store = mm::store::Store::open(":memory:");
    fs::remove_all(tempDir, ec);
    return failures;
}
