// MM-T05 true-peak unit tests (label "unit"). Synthetic signals only — golden
// parity lives in test_true_peak_golden.cpp against the QA corpus. Covers:
//  - analytic overshoot references (half-Nyquist sine, 1 kHz square)
//  - silence floor (-inf), invalid params
//  - per-window series: tile count, warm-up continuity vs whole-file TP,
//    clip-accent classification boundary behavior (VZ-01: >= -0.3 dBTP tile)
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846 // MSVC: <cmath> hides M_PI without _USE_MATH_DEFINES
#endif

#include "mm/engine/true_peak.h"

namespace
{
    int failures = 0;

    void check(bool ok, const std::string& what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what.c_str());
            ++failures;
        }
    }

    // Interleaved stereo buffer helper.
    std::vector<float> interleave(const std::vector<std::vector<float>>& chans)
    {
        const std::size_t frames = chans.front().size();
        std::vector<float> out(frames * chans.size());
        for (std::size_t c = 0; c < chans.size(); ++c)
            for (std::size_t i = 0; i < frames; ++i)
                out[i * chans.size() + c] = chans[c][i];
        return out;
    }

    using namespace mm::engine::loudness;

    void testHalfNyquistSine()
    {
        // Sine at exactly fs/4 (half-Nyquist). The PRE-oracle hann49 model
        // predicted TP == sample peak == 0 dBFS ("grid lands on extrema").
        // The oracle-pinned interpolator (OQ-31 vendor fallback, ffmpeg 8.0
        // libswresample 48k->192k Kaiser b=9 32-tap 1024-phase) has a real
        // +0.46 dB overshoot at this pathological frequency: its phase-90 deg
        // polyphase row applied to the exact +-1/0 pattern sums to ~1.055.
        // Black-box proof: ffmpeg ebur128=peak=true on this exact 1 s buffer
        // reports "Peak: 0.5 dBFS" (scratch probe, ffmpeg 8.0.1-full). The
        // engine must reproduce the oracle, so the assertion pins the
        // oracle-grounded value, not the old model's intuition.
        constexpr double fs = 48000.0;
        std::vector<float> mono(48000);
        for (std::size_t i = 0; i < mono.size(); ++i)
            mono[i] = static_cast<float>(std::sin(2.0 * M_PI * (fs / 4.0) * i / fs));

        const double tp = truePeakDbtp(mono.data(), mono.size(), 1, fs);
        check(std::abs(tp - 0.46) <= 0.1, "fs/4 sine TP == oracle +0.46 dBTP (got " + std::to_string(tp) + ")");
    }

    void testSquareOvershoot()
    {
        // Square at fs/48 (1 kHz @ 48k): flat runs let the interpolator ring to
        // the Gibbs overshoot of the sinc — strictly above the 0 dBFS sample
        // peak. AC-AM-015's fixture clause is golden-checked; this pins the
        // physics floor for the engine on synthetic material.
        constexpr double fs = 48000.0;
        std::vector<float> mono(48000);
        for (std::size_t i = 0; i < mono.size(); ++i)
            mono[i] = ((i / 48) % 2 == 0) ? 1.0f : -1.0f;

        const double tp = truePeakDbtp(mono.data(), mono.size(), 1, fs);
        check(tp >= 0.1, "square TP >= +0.1 dBTP overshoot (got " + std::to_string(tp) + ")");
    }

    void testSilenceAndInvalid()
    {
        constexpr double fs = 48000.0;
        std::vector<float> silent(4800, 0.0f);
        check(std::isinf(truePeakDbtp(silent.data(), silent.size(), 1, fs))
                  && truePeakDbtp(silent.data(), silent.size(), 1, fs) < 0.0,
              "silence TP == -inf");

        check(std::isinf(truePeakDbtp(nullptr, 10, 1, fs)), "null buffer -> -inf");
        check(std::isinf(truePeakDbtp(silent.data(), 0, 1, fs)), "zero frames -> -inf");
        check(std::isinf(truePeakDbtp(silent.data(), silent.size(), 3, fs)), ">2ch rejected -> -inf");
        check(std::isinf(truePeakDbtp(silent.data(), silent.size(), 1, 0.0)), "rate<=0 -> -inf");

        check(truePeakWindows(silent.data(), silent.size(), 1, fs, 0).empty(),
              "invalid-ish params never crash (zero windowFrames guard path)");
    }

    void testWindowSeries()
    {
        // White-noise-like deterministic signal with dense transients: worst
        // case for window-boundary FIR warm-up. Max over tiles must track the
        // whole-file TP closely, and tile count must be exact.
        constexpr double fs = 48000.0;
        std::uint64_t s = 0x2545F4914F6CDD1DULL; // splitmix64, fixed seed (deterministic)
        auto next = [&s]()
        {
            s += 0x9E3779B97F4A7C15ULL;
            std::uint64_t z = s;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return static_cast<float>((static_cast<double>(z >> 11) / 9007199254740992.0) * 2.0 - 1.0);
        };
        std::vector<float> mono(48000);
        for (auto& v : mono)
            v = next() * 0.5f;

        const double fileTp = truePeakDbtp(mono.data(), mono.size(), 1, fs);
        const auto tiles = truePeakWindows(mono.data(), mono.size(), 1, fs, 4800); // 100 ms @ 48k
        check(tiles.size() == 10, "tile count == ceil(48000/4800)");

        double maxTile = -1e300;
        for (double t : tiles)
            maxTile = std::max(maxTile, t);
        // Warm-up carries the FIR context; residual difference is bounded by
        // the 13-frame Hanning-sinc tail — measured well under 0.1 dB here.
        check(std::abs(maxTile - fileTp) <= 0.1,
              "max tile within 0.1 dB of file TP (got " + std::to_string(maxTile)
                  + " vs " + std::to_string(fileTp) + ")");

        // Determinism: identical inputs -> bit-identical series.
        const auto tiles2 = truePeakWindows(mono.data(), mono.size(), 1, fs, 4800);
        check(tiles == tiles2, "window series bit-identical on re-run");
    }

    void testClipAccentClassification()
    {
        // VZ-01 rule: tiles with TP >= -0.3 dBTP get the red clip accent.
        // Build a track whose second half clips and first half does not;
        // classification must light exactly the hot tiles.
        constexpr double fs = 48000.0;
        std::vector<float> mono(24000);
        for (std::size_t i = 0; i < mono.size(); ++i)
            mono[i] = static_cast<float>(std::sin(2.0 * M_PI * 997.0 * i / fs)) * 0.5f; // -6 dBFS

        auto hot = mono;
        for (auto& v : hot)
            v *= 2.0f; // sample peak 1.0 -> TP >= +0.1 dBTP: definitely clip
                       // (1.9x sits at -0.44 dBFS, BELOW the VZ-01 -0.3 dBTP
                       //  threshold and is correctly NOT a clip tile)

        std::vector<float> joined(mono.size() * 2);
        for (std::size_t i = 0; i < mono.size(); ++i)
        {
            joined[i] = mono[i];
            joined[mono.size() + i] = hot[i];
        }

        const auto tiles = truePeakWindows(joined.data(), joined.size(), 1, fs, 4800);
        check(tiles.size() == 10, "joined track tile count");
        bool firstHalfAllCool = true, secondHalfAllHot = true;
        for (std::size_t t = 0; t < tiles.size(); ++t)
        {
            const bool clip = tiles[t] >= -0.3;
            if (t < 5 && clip)
                firstHalfAllCool = false;
            if (t >= 5 && !clip)
                secondHalfAllHot = false;
        }
        check(firstHalfAllCool, "cool half: no tile classified as clip");
        check(secondHalfAllHot, "hot half: every tile classified as clip");
    }
} // namespace

int main()
{
    testHalfNyquistSine();
    testSquareOvershoot();
    testSilenceAndInvalid();
    testWindowSeries();
    testClipAccentClassification();

    std::printf("true-peak-unit: %d failure(s)\n", failures);
    return failures;
}
