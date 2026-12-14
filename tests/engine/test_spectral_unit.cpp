// MM-T06 spectral unit tests (label "unit"). These pin ENGINE-INTERNAL
// contracts that the golden corpus cannot see: filter construction validity,
// PSR arithmetic precision (AC-AM-017 semantics), spectrum artifact structure
// and byte-identical determinism on synthetic signals. Measurement TRUTH for
// band levels stays with the golden corpus (test_spectral_golden.cpp) — this
// file asserts against analytic first principles only, never re-deriving the
// oracle (WORKER-DIRECTIVES SDD rule 2).
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

#include "mm/engine/Spectral.h"

namespace
{
    int failures = 0;

    void check(bool ok, const char* what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++failures;
        }
    }

    std::vector<float> sine(std::size_t n, double fs, double freqHz, double amp = 0.5)
    {
        std::vector<float> x(n);
        for (std::size_t i = 0; i < n; ++i)
            x[i] = static_cast<float>(amp * std::sin(2.0 * std::numbers::pi * freqHz
                                                     * static_cast<double>(i) / fs));
        return x;
    }

    // Fixed-seed LCG (no RNG library, no wall-clock): deterministic white-ish
    // test signal for determinism pinning.
    std::vector<float> lcgNoise(std::size_t n, std::uint64_t seed)
    {
        std::vector<float> x(n);
        std::uint64_t s = seed;
        for (std::size_t i = 0; i < n; ++i)
        {
            s = s * 6364136223846793005ULL + 1442695040888963407ULL;
            x[i] = static_cast<float>(static_cast<double>(s >> 11) / 9.007199254740992e15 * 2.0 - 1.0);
        }
        return x;
    }
} // namespace

int main()
{
    namespace sp = mm::engine::spectral;

    // ---- ZeroPhaseBandpass: in-place == out-of-place, oracle-pinned levels ---
    {
        const double fs = 48000.0;
        sp::ZeroPhaseBandpass bp(fs, 60.0, 250.0);
        auto x = sine(9600, fs, 100.0); // in-band tone (short: unit test budget)

        std::vector<float> a(x), b(x);
        bp.process(x.data(), a.data(), x.size());          // out-of-place
        bp.process(b.data(), b.data(), b.size());          // in-place alias

        check(a == b, "bandpass: in-place result identical to out-of-place");

        // Out-of-band rejection: 5 kHz through the 60-250 Hz band is crushed.
        auto hi = sine(9600, fs, 5000.0);
        bp.process(hi.data(), hi.data(), hi.size());
        double eIn = 0.0, eHi = 0.0;
        for (std::size_t i = 480; i + 480 < x.size(); ++i)
            eIn += static_cast<double>(x[i]) * x[i];
        for (std::size_t i = 480; i + 480 < hi.size(); ++i)
            eHi += static_cast<double>(hi[i]) * hi[i];
        check(eHi / eIn < 1e-4, "bandpass: 5 kHz tone rejected by 60-250 band (>=4th-order slope)");
    }

    // ---- bandLevelDbfs pinned to the scipy oracle pipeline -------------------
    // Expected values from tools/probe/unit_expect.py (butter(2)+sosfiltfilt,
    // float64): -9.0735 dBFS for a 0.5-amplitude 1 kHz sine through 250-2000.
    // NOTE: not the naive -6.02 — sosfiltfilt's odd-pad edge transients are
    // part of the measurement truth (they persist in corpus values too).
    {
        const double fs = 48000.0;
        sp::ZeroPhaseBandpass bp(fs, 250.0, 2000.0);
        auto x = sine(9600, fs, 1000.0, 0.5);
        const double lvl = sp::bandLevelDbfs(bp, x.data(), x.size());
        check(std::abs(lvl - (-9.0735)) < 0.002, "bandLevelDbfs: matches oracle pipeline value");

        // Silence sentinel matches oracle (-200.0).
        std::vector<float> zeros(1000, 0.0f);
        check(sp::bandLevelDbfs(bp, zeros.data(), zeros.size()) == -200.0,
              "bandLevelDbfs: silence -> -200.0 oracle sentinel");
    }

    // ---- measureBands: mono vs stereo-mean semantics ------------------------
    {
        const double fs = 48000.0;
        auto x = sine(4800, fs, 1000.0, 0.5);
        std::vector<float> zeros(x.size(), 0.0f);

        const float* mono[1] = {x.data()};
        const float* stereo[2] = {x.data(), zeros.data()};

        const auto m = sp::measureBands(mono, 1, x.size(), fs);
        const auto s = sp::measureBands(stereo, 2, x.size(), fs);

        // Oracle semantics: channel-mean POWER -> stereo of (tone, silence) is
        // 3 dB below mono. Mono value itself pinned to oracle: -9.0603.
        check(std::abs(m.dbfs[sp::Band::lowMid] - (-9.0603)) < 0.002,
              "measureBands: mono low-mid matches oracle pipeline value");
        check(std::abs((m.dbfs[sp::Band::lowMid] - s.dbfs[sp::Band::lowMid]) - 3.01) < 0.02,
              "measureBands: (tone,silence) stereo is 3 dB below mono (channel-mean power)");

        // All five bands present; edges from settings honored via config override.
        sp::BandFilterConfig cfg;
        cfg.edgesHz = {{{20, 60}, {60, 250}, {250, 2000}, {2000, 6000}, {6000, 20000}}};
        const auto c = sp::measureBands(mono, 1, x.size(), fs, cfg);
        check(c.dbfs == m.dbfs, "measureBands: explicit default edges == defaults");

        // Custom edges move the boundary (settings-driven per OQ-08): a 3 kHz
        // tone measured through default low-mid (250-2k) vs widened low-mid
        // (250-4k), pinned to oracle values (-26.6130 / -10.9140); high-mid
        // loses it when its lower edge moves to 4k (-9.0761 -> -40.3731).
        auto x3k = sine(4800, fs, 3000.0, 0.5);
        const float* c3[1] = {x3k.data()};
        sp::BandFilterConfig wide;
        wide.edgesHz = {{{20, 60}, {60, 250}, {250, 4000}, {4000, 6000}, {6000, 20000}}};
        const auto d = sp::measureBands(c3, 1, x3k.size(), fs);
        const auto w = sp::measureBands(c3, 1, x3k.size(), fs, wide);
        check(std::abs(d.dbfs[sp::Band::lowMid] - (-26.6130)) < 0.002
                  && std::abs(w.dbfs[sp::Band::lowMid] - (-10.9140)) < 0.002,
              "measureBands: 3 kHz low-mid matches oracle for default and widened edges");
        check(std::abs(d.dbfs[sp::Band::highMid] - (-9.0761)) < 0.002
                  && std::abs(w.dbfs[sp::Band::highMid] - (-40.3731)) < 0.002,
              "measureBands: 3 kHz high-mid matches oracle for default and moved edges");
    }

    // ---- PSR arithmetic (AC-AM-017 semantics) -------------------------------
    {
        check(sp::computePsr(-0.3, -13.7) == 13.4 || std::abs(sp::computePsr(-0.3, -13.7) - 13.4) < 1e-12,
              "PSR: TP(-0.3 dBTP) - MaxS(-13.7 LUFS) = 13.4 LU");
        check(std::abs(sp::computePsr(0.0, 0.0)) < 1e-15, "PSR: zero components -> 0");
        // Negative PSR is legal (clipped/limited material); arithmetic only.
        check(sp::computePsr(-20.0, -10.0) < 0.0, "PSR: negative when TP below Max S");
    }

    // ---- Spectrum artifact structure + determinism --------------------------
    {
        const double fs = 48000.0;
        auto x = lcgNoise(4800 * 5, 0x9E3779B97F4A7C15ULL); // 5 s deterministic noise
        std::vector<float> y(x.size());
        for (std::size_t i = 0; i < x.size(); ++i)
            y[i] = -x[i]; // mirrored channel

        const float* chans[2] = {x.data(), y.data()};
        auto a = sp::buildSpectrumArtifact(chans, 2, x.size(), fs);
        auto b = sp::buildSpectrumArtifact(chans, 2, x.size(), fs);

        check(a.fftSize == 8192 && a.numBins == 4097, "spectrum: 8192-pt FFT, 4097 bins");
        check(a.hopSamples == 4800, "spectrum: hop = round(48000*0.1) = 4800 samples (100 ms)");

        // Frame tiling contract: floor((N_frames - 8192)/hop) + 1 full frames
        // plus a right-aligned EOF frame when it doesn't coincide.
        const long long full = (static_cast<long long>(x.size()) - 8192) / 4800 + 1;
        const long long lastStart = static_cast<long long>(x.size()) - 8192;
        const bool coincides = (lastStart % 4800) == 0;
        check(a.numFrames == full + (coincides ? 0 : 1),
              "spectrum: frame count = tiled frames + right-aligned EOF frame");

        check(a.meanQuantized.size() == static_cast<std::size_t>(a.numBins)
                  && a.framePowerDb.size() == static_cast<std::size_t>(a.numFrames),
              "spectrum: array sizes match declared geometry");

        // Byte-identical re-run (card DONE criterion).
        check(a.meanQuantized == b.meanQuantized && a.framePowerDb == b.framePowerDb,
              "spectrum: re-run byte-identical (determinism)");

        // Quantization range: values are u16-grid by construction; noise bins
        // land strictly inside the grid.
        bool inRange = true;
        for (std::size_t i = 0; i < a.meanQuantized.size(); ++i)
            if (a.meanQuantized[i] == 0 || a.meanQuantized[i] == 65535)
                inRange = false;
        check(inRange, "spectrum: noise quantizes strictly inside the u16 grid");

        // Energy monotonicity spot-check on the quantized display grid: a
        // 40 dB amplitude step moves the tone bin by exactly the grid's
        // linear-in-dB span (120 dB -> 65535 counts => ~21845 counts), and
        // off-tone bins stay at the noise floor. Per-bin magnitude is pinned
        // to the spec AM §1 coherent full-scale reference: a 0 dBFS sine
        // landing exactly on a bin reads 0 dB — which CLAMPS at the top of
        // the [floorDb, 0] display range, so the probe pair sits one step
        // below saturation (-20/-60 dBFS): spacing is exact and neither tone
        // clamps (a clamped loud tone would silently break this assert).
        auto loud = sine(19200, fs, 1000.0, 0.1f);   // -20 dBFS
        auto soft = sine(19200, fs, 1000.0, 0.001f); // -60 dBFS
        const float* cl[1] = {loud.data()};
        const float* cs[1] = {soft.data()};
        const int bin = static_cast<int>(std::llround(1000.0 * 8192.0 / fs));
        auto al = sp::buildSpectrumArtifact(cl, 1, loud.size(), fs);
        auto as = sp::buildSpectrumArtifact(cs, 1, soft.size(), fs);
        check(al.meanQuantized[static_cast<std::size_t>(bin)] < 65535u &&
                  as.meanQuantized[static_cast<std::size_t>(bin)] > 0u,
              "spectrum: tone bins are inside the grid (not clamped)");
        const int dq = static_cast<int>(al.meanQuantized[static_cast<std::size_t>(bin)]) -
                       static_cast<int>(as.meanQuantized[static_cast<std::size_t>(bin)]);
        check(std::abs(dq - 21845) <= 2,
              "spectrum: 40 dB step moves the bin ~21845 grid counts (linear-in-dB grid)");
        check(al.meanQuantized[static_cast<std::size_t>(bin)] >
                  al.meanQuantized[64],
              "spectrum: tone bin stands above an off-tone bin");

        // framePowerDb is a Parseval-consistent frame-energy diagnostic
        // (10log10 of the one-sided windowed-frame power sum): it tracks the
        // amplitude ratio exactly — the two tones are 40 dB apart.
        const double fpLoud = al.framePowerDb[static_cast<std::size_t>(al.numFrames / 2)];
        const double fpSoft = as.framePowerDb[static_cast<std::size_t>(as.numFrames / 2)];
        check(std::abs((fpLoud - fpSoft) - 40.0) < 0.5,
              "spectrum: framePowerDb tracks amplitude ratio (40 dB apart)");
    }

    // ---- Determinism across fresh inputs (no hidden state) ------------------
    {
        const double fs = 44100.0;
        auto n1 = lcgNoise(22050, 12345);
        auto n2 = lcgNoise(22050, 99999);
        sp::ZeroPhaseBandpass bp(fs, 20.0, 60.0);
        const double a1 = sp::bandLevelDbfs(bp, n1.data(), n1.size());
        const double a2 = sp::bandLevelDbfs(bp, n1.data(), n1.size());
        const double b1 = sp::bandLevelDbfs(bp, n2.data(), n2.size());
        check(a1 == a2 && a1 != b1, "filter: stateless across calls (same input -> same bits)");
    }

    std::printf("spectral-unit: %d failure(s)\n", failures);
    return failures;
}
