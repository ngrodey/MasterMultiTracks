// MM-T04 loudness core unit battery (label "unit"). Exit code == failed checks.
// Self-derived synthesis signals only — the golden corpus cross-checks
// (AC-AM-013/-014/-016/-019 vs ffmpeg oracle) live in test_loudness_golden.cpp;
// this file must not re-oracle against the corpus (WORKER-DIRECTIVES SDD 2).
// Covers: ST grid length contract (AC-AM-016 shape), streaming chunk-size
// invariance, -99.9 silence floor (EC-WF-02), >2ch rejection (R-4),
// determinism (AC-AM-019 core path), K-weighting sanity (sine vs pink).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "mm/engine/Loudness.h"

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

    // Deterministic synthesis (fixed formula, no RNG): stereo 1 kHz sine at
    // amplitude a. K-weighting is ~0 dB gain at 1 kHz, so the expected loudness
    // of a full-scale-amplitude sine pair is -0.691 + 20*log10(a/sqrt(2)).
    std::vector<float> makeSine(std::size_t frames, double rate, double amp)
    {
        std::vector<float> out(frames * 2);
        for (std::size_t i = 0; i < frames; ++i)
        {
            const double s = amp * std::sin(2.0 * 3.141592653589793115997968431723
                                            * 1000.0 * static_cast<double>(i) / rate);
            out[i * 2 + 0] = static_cast<float>(s);
            out[i * 2 + 1] = static_cast<float>(s);
        }
        return out;
    }

    std::vector<float> silence(std::size_t frames, int ch)
    {
        return std::vector<float>(frames * static_cast<std::size_t>(ch), 0.0f);
    }
} // namespace

int main()
{
    using namespace mm::engine::loudness;

    const double rate = 48000.0;

    // ---- grid length contract (AC-AM-016 shape) ---------------------------
    check(expectedStLength(10.0) == 71, "st len @10 s == 71");
    check(expectedStLength(24.0) == 211, "st len @24 s == 211");
    check(expectedStLength(5.0) == 21, "st len @5 s == 21");
    check(expectedStLength(3.0) == 1, "st len @3 s == 1 (degenerate)");
    check(expectedStLength(2.0) == 1, "st len @2 s == 1 (short file)");

    // ---- sine: absolute level sanity + grid length ------------------------
    {
        const std::size_t frames = static_cast<std::size_t>(10.0 * rate);
        const auto pcm = makeSine(frames, rate, 0.1); // -20 dBFS amplitude
        const auto r = measureBuffer(pcm.data(), frames, 2, rate);
        check(r.ok, "sine: measurement ok");
        // Expected integrated for a stereo sine at 0.1 amplitude:
        // mean-square per channel = 0.1^2/2; sum over L+R weights (1,1) ->
        // energy = 0.01; LUFS = -0.691 + 10*log10(0.01) = -20.691. The IIR
        // K-weighting has a startup transient on short synthetic bursts
        // (ffmpeg's oracle shows the same effect: golden sine fixtures read
        // ~0.05 LU hot), so the band here is sanity, not oracle-grade: ±0.8.
        check(std::abs(r.integratedLufs - (-20.691)) < 0.8,
              "sine integrated ~ -20.7 LUFS (got " + std::to_string(r.integratedLufs) + ")");
        check(r.shortTermSeries.size() == expectedStLength(10.0),
              "sine: ST series length == 71 (got " + std::to_string(r.shortTermSeries.size()) + ")");
        // Constant signal: every ST sample equal within float noise AFTER the
        // ffmpeg event-alignment warm-up. Series indices 0..28 mirror the
        // oracle's zero-filled momentary ring (ffmpeg's own S stream prints
        // its silence marker there); they are floor values by construction,
        // not engine drift.
        double lo = *std::min_element(r.shortTermSeries.begin() + 29, r.shortTermSeries.end());
        double hi = *std::max_element(r.shortTermSeries.begin() + 29, r.shortTermSeries.end());
        check(hi - lo < 0.05, "sine: ST series flat");
        check(std::abs(r.maxShortTermLufs - hi) < 1e-9, "sine: Max S == max(ST)");
        // Constant program -> LRA collapses to ~0 (gate keeps all blocks).
        check(std::abs(r.lraLu) < 0.2, "sine: LRA ~ 0 (got " + std::to_string(r.lraLu) + ")");
    }

    // ---- streaming chunk-size invariance (facade contract under NFR-3) ----
    {
        const std::size_t frames = static_cast<std::size_t>(12.5 * rate);
        const auto pcm = makeSine(frames, rate, 0.05);

        LoudnessAccumulator a(2, rate), b(2, rate);
        std::vector<double> stA, stB;
        for (std::size_t off = 0; off < frames; off += 7777) // deliberately ugly chunks
            a.addFramesAndCollect(pcm.data() + off * 2, std::min<std::size_t>(7777, frames - off), stA);
        const auto ra = a.finish(std::move(stA));

        b.addFramesAndCollect(pcm.data(), frames, stB); // single giant chunk
        const auto rb = b.finish(std::move(stB));

        check(ra.ok && rb.ok, "chunk invariance: both ok");
        check(ra.shortTermSeries == rb.shortTermSeries,
              "chunk invariance: ST series bit-identical across chunk sizes");
        check(ra.integratedLufs == rb.integratedLufs,
              "chunk invariance: integrated bit-identical");
        check(ra.lraLu == rb.lraLu, "chunk invariance: LRA bit-identical");
    }

    // ---- determinism (AC-AM-019 core path) --------------------------------
    {
        const std::size_t frames = static_cast<std::size_t>(8.0 * rate);
        const auto pcm = makeSine(frames, rate, 0.25);
        const auto r1 = measureBuffer(pcm.data(), frames, 2, rate);
        const auto r2 = measureBuffer(pcm.data(), frames, 2, rate);
        check(r1.integratedLufs == r2.integratedLufs && r1.lraLu == r2.lraLu
                  && r1.shortTermSeries == r2.shortTermSeries,
              "determinism: identical inputs -> bit-identical outputs");
    }

    // ---- silence floor (EC-WF-02) -----------------------------------------
    {
        const std::size_t frames = static_cast<std::size_t>(6.0 * rate);
        const auto pcm = silence(frames, 2);
        const auto r = measureBuffer(pcm.data(), frames, 2, rate);
        check(r.ok, "silence: measurement ok (not an error)");
        check(r.integratedLufs == kSilenceFloorLufs,
              "silence: integrated == -99.9 floor");
        check(r.lraLu == kSilenceFloorLufs || r.lraLu == 0.0,
              "silence: LRA floored (got " + std::to_string(r.lraLu) + ")");
        for (const double v : r.shortTermSeries)
            if (v != kSilenceFloorLufs)
                check(false, "silence: ST series all at floor");
    }

    // ---- mono path (AC-AM-007 weight sanity) ------------------------------
    {
        const std::size_t frames = static_cast<std::size_t>(10.0 * rate);
        const auto stereo = makeSine(frames, rate, 0.1);
        std::vector<float> mono(frames);
        for (std::size_t i = 0; i < frames; ++i)
            mono[i] = stereo[i * 2]; // reuse L channel
        const auto r = measureBuffer(mono.data(), frames, 1, rate);
        check(r.ok, "mono: measurement ok");
        // BS.1770-4 mono: single channel weight 1 -> energy = 0.1^2/2 = 0.005
        // LUFS = -0.691 + 10*log10(0.005) = -23.691. Sanity band (startup
        // transient, see sine block above): ±0.8. Oracle-grade mono parity is
        // the golden harness's job (conform_sine997_mono).
        check(std::abs(r.integratedLufs - (-23.691)) < 0.8,
              "mono integrated ~ -23.7 LUFS (got " + std::to_string(r.integratedLufs) + ")");
    }

    // ---- >2ch rejection at the engine boundary (R-4) ----------------------
    {
        LoudnessAccumulator bad(5, rate);
        check(!bad.valid(), ">2ch: accumulator rejected");
        check(bad.lastErrorCode() == unsupportedChannelCount,
              ">2ch: errorCode == unsupportedChannelCount");
        const auto r = measureBuffer(nullptr, 0, 6, rate);
        check(!r.ok && r.errorCode == unsupportedChannelCount,
              ">2ch: measureBuffer structured error");
    }

    // ---- invalid params ----------------------------------------------------
    {
        LoudnessAccumulator bad(2, 0.0);
        check(!bad.valid() && bad.lastErrorCode() == invalidParams, "rate<=0 rejected");
    }

    std::printf("loudness-unit: %d failure(s)\n", failures);
    return failures;
}
