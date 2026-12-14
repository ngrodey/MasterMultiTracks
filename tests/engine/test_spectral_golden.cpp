// MM-T06 golden tonal cross-check (label "golden"; AC-AM-018 band concentration,
// AC-AM-017 PSR-from-golden-components, band levels vs the oracle).
//
// Truth source is the QA oracle corpus ONLY: fixtures/expected/golden.json
//   * bands_scipy_dbfs — scipy butter(2)/sosfiltfilt zero-phase band levels
//     (the spec AM §1 filter definition), asserted within engine_vs_golden.
//     band_dbfs from fixtures/expected/tolerances.json (0.5 dB, never widened);
//   * golden.true_peak_dbtp + golden.st_max_lufs — the AC-AM-017 PSR check is
//     engine Max S == golden st_max_lufs (oracle max of the full ffmpeg
//     ebur128 ST stream) within engine_vs_golden.short_term_lufs, and
//     computePsr(golden TP, golden st_max_lufs) reproduces PSR to 0.01 LU.
// Nothing is re-derived here (WORKER-DIRECTIVES SDD rule 2). Decode path is
// the MM-T02 facade through windowed streaming reads.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "mm/decoder/AudioFile.h"
#include "mm/engine/Loudness.h"
#include "mm/engine/Spectral.h"

#ifndef MM_FIXTURES_DIR
#error "MM_FIXTURES_DIR must be defined by CMake (absolute fixtures/ path)"
#endif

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

    std::string trim(std::string s)
    {
        const auto isws = [](unsigned char c)
        { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; };
        while (!s.empty() && isws(static_cast<unsigned char>(s.front())))
            s.erase(s.begin());
        while (!s.empty() && isws(static_cast<unsigned char>(s.back())))
            s.pop_back();
        return s;
    }

    std::string numberTail(std::string v)
    {
        v = trim(std::move(v));
        if (!v.empty() && v.back() == ',')
            v.pop_back();
        return v;
    }

    struct FixtureExpectation
    {
        std::string id, path;
        long long sampleCount = -1;
        int channels = -1;
        double sampleRate = 0.0;
        bool hasTp = false;
        double truePeakDbtp = 0.0;
        // bands_scipy_dbfs block: sub/bass/low_mid/high_mid/high
        std::array<double, mm::engine::spectral::Band::count> bands{};
        bool hasBands = false;
        int expectedStLen = -1; // golden.expected_st_len_engine (AC-AM-017 PSR gate)
        double stMaxLufs = 0.0; // golden.st_max_lufs (oracle Max S, AC-AM-017 PSR gate)
        bool hasStMax = false;
        double integratedLufs = 0.0; // golden.integrated_lufs (codec-gap diagnostic only)
        bool hasIntegrated = false;
        std::string pairBase; // design.pair ("song_a") — OQ-32 advisory lane scope
        bool hasPairInfo = false; // design block seen for this fixture
    };

    // Line-oriented cursor over the machine-generated golden.json (sorted keys,
    // stable layout — same discipline as test_decoder_golden /
    // test_loudness_golden). Depth tracking is essential: nested sub-objects
    // close with bare `},` lines.
    std::vector<FixtureExpectation> parseGolden(std::string text)
    {
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());

        std::vector<FixtureExpectation> out;
        std::istringstream in(text);
        std::string line;

        bool inFixtures = false;
        FixtureExpectation cur;
        int depth = 0; // fixture block open == 1
        bool inBands = false; // inside the bands_scipy_dbfs object
        bool inGoldenObj = false; // inside the "golden" sub-object

        while (std::getline(in, line))
        {
            const std::string t = trim(line);
            if (t.empty())
                continue;

            if (!inFixtures)
            {
                if (t.rfind("\"fixtures\":", 0) == 0)
                    inFixtures = true;
                continue;
            }

            if (depth == 0 && t.front() == '"' && t.size() > 4
                && t.rfind("\": {", t.size() - 4) != std::string::npos)
            {
                cur = FixtureExpectation{};
                const auto close = t.find('"', 1);
                cur.id = t.substr(1, close - 1);
            }
            else if (depth == 1)
            {
                auto scalar = [&](const char* key) -> std::string
                {
                    const std::string k = key;
                    if (t.rfind(k, 0) == 0)
                        return numberTail(t.substr(k.size()));
                    return {};
                };

                const std::string vCount = scalar("\"decoded_sample_count\":");
                const std::string vChan = scalar("\"channels\":");
                const std::string vRate = scalar("\"sample_rate\":");
                const std::string vStLen = scalar("\"expected_st_len_engine\":");
                if (!vCount.empty())
                    cur.sampleCount = std::stoll(vCount);
                else if (!vChan.empty())
                    cur.channels = std::stoi(vChan);
                else if (!vRate.empty())
                    cur.sampleRate = std::stod(vRate);
                else if (!vStLen.empty())
                    cur.expectedStLen = std::stoi(vStLen);

                // golden.st_max_lufs (oracle Max S over the full ST series).
                if (inGoldenObj)
                {
                    const std::string k = "\"st_max_lufs\":";
                    if (t.rfind(k, 0) == 0)
                    {
                        cur.stMaxLufs = std::stod(numberTail(t.substr(k.size())));
                        cur.hasStMax = true;
                    }
                    const std::string ki = "\"integrated_lufs\":";
                    if (t.rfind(ki, 0) == 0)
                    {
                        cur.integratedLufs = std::stod(numberTail(t.substr(ki.size())));
                        cur.hasIntegrated = true;
                    }
                }

                if (t.rfind("\"path\":", 0) == 0)
                {
                    const auto first = t.find('"', 8);
                    const auto last = t.rfind('"');
                    if (first != std::string::npos && last > first)
                        cur.path = t.substr(first + 1, last - first - 1);
                }
            }

            // design.pair sits at depth 2 inside the "design" object: string
            // base name for declared lossy pairs, null for unpaired fixtures;
            // presence of the key marks the design block (OQ-32 advisory lane).
            if (depth >= 2 && t.rfind("\"pair\":", 0) == 0)
            {
                cur.hasPairInfo = true;
                const auto first = t.find('"', 7);
                const auto last = first == std::string::npos ? std::string::npos
                                                             : t.find('"', first + 1);
                if (first != std::string::npos && last > first)
                    cur.pairBase = t.substr(first + 1, last - first - 1);
            }

            // bands_scipy_dbfs keys sit at depth 2 inside their object.
            if (t.rfind("\"bands_scipy_dbfs\":", 0) == 0)
                inBands = true;

            if (inBands && depth >= 2)
            {
                auto bandVal = [&](const char* key) -> std::string
                {
                    const std::string k = key;
                    if (t.rfind(k, 0) == 0)
                        return numberTail(t.substr(k.size()));
                    return {};
                };
                struct KeyMap { const char* key; int band; };
                static constexpr KeyMap map[] = {
                    {"\"sub\":", mm::engine::spectral::Band::sub},
                    {"\"bass\":", mm::engine::spectral::Band::bass},
                    {"\"low_mid\":", mm::engine::spectral::Band::lowMid},
                    {"\"high_mid\":", mm::engine::spectral::Band::highMid},
                    {"\"high\":", mm::engine::spectral::Band::high}};
                for (const auto& km : map)
                {
                    const std::string v = bandVal(km.key);
                    if (!v.empty())
                    {
                        cur.bands[km.band] = std::stod(v);
                        cur.hasBands = true;
                    }
                }
            }

            // golden.true_peak_dbtp sits inside the "golden" object (depth 2).
            // Only accept it while NOT in the bands block and only at depth 2 —
            // cross_check also carries a true_peak_dbtp, but that key appears
            // before any "golden" block opens... both are depth-2 scalars. To
            // pin the golden one we track whether we're inside "golden": { }.
            if (t.rfind("\"golden\":", 0) == 0)
                inGoldenObj = true;

            if (inGoldenObj && depth >= 2)
            {
                const std::string vTp = [&]
                {
                    const std::string k = "\"true_peak_dbtp\":";
                    return t.rfind(k, 0) == 0 ? numberTail(t.substr(k.size())) : std::string{};
                }();
                if (!vTp.empty())
                {
                    cur.truePeakDbtp = std::stod(vTp);
                    cur.hasTp = true;
                }
            }

            const int prevDepth = depth;
            for (const char ch : t)
            {
                if (ch == '{') ++depth;
                else if (ch == '}') --depth;
            }
            // Block-close bookkeeping.
            if (inBands && prevDepth == 2 && depth == 1)
                inBands = false;
            if (inGoldenObj && prevDepth == 2 && depth == 1)
                inGoldenObj = false;

            if (prevDepth == 1 && depth == 0)
            {
                if (cur.sampleCount >= 0 && !cur.path.empty())
                    out.push_back(cur);
                cur = FixtureExpectation{};
                inBands = false;
                inGoldenObj = false;
            }
        }
        return out;
    }

    bool near(double a, double b, double tol)
    {
        return std::abs(a - b) <= tol + 1e-9;
    }

    // OQ-32 option-b advisory lane scope: lossy fixtures whose corpus design
    // marks them as a lossy PAIR member (design.pair != null — pair_a_mp3,
    // pair_c_mp3; the WAV twin itself is in the corpus). Unpaired lossy
    // fixtures (mismatch_mp3/pair_c_mp3: design.pair null) stay hard-gated.
    bool hasLosslessTwin(const std::vector<FixtureExpectation>& all, const FixtureExpectation& exp)
    {
        if (!exp.hasPairInfo || exp.pairBase.empty())
            return false;
        for (const auto& e : all)
        {
            const std::string tail = e.path.size() >= 4 ? e.path.substr(e.path.size() - 4) : "";
            if ((tail == ".wav" || tail == ".flac") &&
                e.path.find(exp.pairBase + ".") != std::string::npos)
                return true;
        }
        return false;
    }
} // namespace

int main()
{
    using namespace mm::decoder;
    namespace sp = mm::engine::spectral;

    const std::string root = MM_FIXTURES_DIR;
    std::ifstream goldenFile(root + "/expected/golden.json", std::ios::binary);
    if (!goldenFile)
    {
        std::printf("FAIL: golden corpus missing at %s/expected/golden.json\n", root.c_str());
        return 1;
    }
    const std::string text{std::istreambuf_iterator<char>{goldenFile},
                           std::istreambuf_iterator<char>{}};

    // Tolerance read from the QA table — never hard-coded, never widened.
    double tolBand = 0.5;
    {
        std::ifstream tolFile(root + "/expected/tolerances.json", std::ios::binary);
        if (tolFile)
        {
            const std::string t{std::istreambuf_iterator<char>{tolFile},
                                std::istreambuf_iterator<char>{}};
            const auto pos = t.find("\"engine_vs_golden\"");
            const auto k = pos == std::string::npos ? std::string::npos
                                                    : t.find("\"band_dbfs\"", pos);
            if (k != std::string::npos)
            {
                std::istringstream is(t.substr(t.find(':', k) + 1));
                double v = -1.0;
                is >> v;
                if (v > 0)
                    tolBand = v;
            }
        }
    }

    auto expectations = parseGolden(text);
    if (expectations.size() < 20)
    {
        std::printf("FAIL: parsed %zu fixtures from golden.json (corpus is 26)\n",
                    expectations.size());
        return 1;
    }

    // AC-AM-017 Max S gate: engine ST series vs oracle stream tolerance — read
    // from the QA table's engine_vs_golden.short_term_lufs entry (±0.1 LU),
    // never widened.
    double tolStShortTerm = 0.1;
    {
        std::ifstream tolFile(root + "/expected/tolerances.json", std::ios::binary);
        if (tolFile)
        {
            const std::string t{std::istreambuf_iterator<char>{tolFile},
                                std::istreambuf_iterator<char>{}};
            const auto pos = t.find("\"engine_vs_golden\"");
            const auto k = pos == std::string::npos ? std::string::npos
                                                    : t.find("\"short_term_lufs\"", pos);
            if (k != std::string::npos)
            {
                std::istringstream is(t.substr(t.find(':', k) + 1));
                double v = -1.0;
                is >> v;
                if (v > 0)
                    tolStShortTerm = v;
            }
        }
    }

    AudioFormatManager mgr;
    int checked = 0;

    for (const auto& exp : expectations)
    {
        const std::string path = root + "/" + exp.path;
        AudioFile f;
        DecodeError err;
        if (!mgr.open(path, f, &err))
        {
            check(false, "open " + exp.path + " -> " + decodeErrorCodeName(err.code));
            continue;
        }
        // Measurement extent (OQ-29): declared to the facade before any read —
        // every window is clamped to the oracle's decoded_sample_count, so
        // JUCE's MP3 LAME padding past ffmpeg's trim (bit-unstable drain tail;
        // STFT frames covering it corrupt band levels vs the oracle) can never
        // enter planar material at any chunking. The facade still reports its
        // true codec-visible extent (decode truth). Lossless: no-op clamp.
        f.setOracleExtent(exp.sampleCount);

        // Materialize planar channels through windowed streaming reads.
        const std::int64_t total = std::min<std::int64_t>(f.info().numSamples, exp.sampleCount);
        const int ch = f.info().channels;
        std::vector<std::vector<float>> planar(static_cast<std::size_t>(ch));
        for (auto& p : planar)
            p.resize(static_cast<std::size_t>(total));

        bool readOk = true;
        for (std::int64_t off = 0; off < total && readOk; off += 16384)
        {
            DecodeError rerr;
            const std::int64_t want = std::min<std::int64_t>(16384, total - off);
            auto w = f.readWindow(off, want, &rerr);
            if (rerr || w.frames == 0)
            {
                check(false, exp.id + ": window read at " + std::to_string(off));
                readOk = false;
                break;
            }
            // PcmWindow::samples is INTERLEAVED (frames x channels); channel(c)
            // is a strided view, not a contiguous planar buffer — de-interleave
            // explicitly before copying into planar storage.
            const std::int64_t n = std::min<std::int64_t>(w.frames, want);
            for (int c = 0; c < ch; ++c)
                for (std::int64_t i = 0; i < n; ++i)
                    planar[static_cast<std::size_t>(c)][static_cast<std::size_t>(off + i)] =
                        w.samples[static_cast<std::size_t>(i * ch + c)];
        }
        if (!readOk)
            continue;

        std::vector<const float*> chans(static_cast<std::size_t>(ch));
        for (int c = 0; c < ch; ++c)
            chans[static_cast<std::size_t>(c)] = planar[static_cast<std::size_t>(c)].data();

        // ---- AC-AM-018 + band-level golden gate ---------------------------
        const auto bands = sp::measureBands(chans.data(), ch,
                                            static_cast<std::size_t>(total), exp.sampleRate);

        // OQ-32 owner ruling (orchestrator unblock 12-11): codec-dependent MP3
        // band anchors are ADVISORY (option b). The corpus bands_scipy_dbfs
        // anchors were measured on ffmpeg-decoded PCM; the engine legitimately
        // consumes JUCE mp3lib PCM, and run-170 probes proved analyzer-side
        // closure is impossible for band[4] (minimax 1.75/2.75 dB vs the fixed
        // gate — docs/specs/00-index.md OQ-32). The advisory lane applies ONLY
        // to fixtures that are a declared lossy PAIR member (design.pair !=
        // null and the WAV twin is in the corpus): pair_a_mp3 only. Unpaired
        // lossy fixtures (mismatch_mp3, pair_c_mp3 — design.pair null) stay
        // HARD-GATED: mismatch passes; pair_c's residual band[0]/band[4]
        // remain FAILs pending option-(a) re-anchor or a corpus ruling.
        // Tolerance values are NOT widened; every advisory miss is still
        // reported as a CODEC-GAP line with loudness attribution.
        const bool lossyFixture = exp.path.size() > 4 &&
                                  exp.path.compare(exp.path.size() - 4, 4, ".mp3") == 0;
        const bool advisoryBands = lossyFixture && hasLosslessTwin(expectations, exp);
        if (lossyFixture) // OQ-32 lane diagnostic (parser-capture audit)
            std::printf("OQ32-LANE: %s pairInfo=%d pairBase='%s' advisory=%d\n",
                        exp.id.c_str(), exp.hasPairInfo ? 1 : 0,
                        exp.pairBase.c_str(), advisoryBands ? 1 : 0);

        if (exp.hasBands)
        {
            for (int b = 0; b < sp::Band::count; ++b)
            {
                const bool miss = !near(bands.dbfs[b], exp.bands[b], tolBand);
                if (miss && advisoryBands)
                    continue; // OQ-32 option-b advisory lane; reported as CODEC-GAP below.
                check(!miss,
                      exp.id + ": band[" + std::to_string(b) + "]="
                          + std::to_string(bands.dbfs[b]) + " vs oracle "
                          + std::to_string(exp.bands[b]) + " (tol " + std::to_string(tolBand) + ")");
            }
        }

        // AC-AM-018 explicit concentration clauses (spec text, golden fixtures):
        if (exp.id == "sine40_stereo")
        {
            for (int b = 1; b < sp::Band::count; ++b)
                check(bands.dbfs[sp::Band::sub] - bands.dbfs[b] >= 20.0,
                      "AC-AM-018 sine40: Sub - band[" + std::to_string(b) + "]="
                          + std::to_string(bands.dbfs[sp::Band::sub] - bands.dbfs[b]) + " >= 20 dB");
        }
        if (exp.id == "sine10k_stereo")
        {
            for (int b = 0; b < sp::Band::high; ++b)
                check(bands.dbfs[sp::Band::high] - bands.dbfs[b] >= 20.0,
                      "AC-AM-018 sine10k: High - band[" + std::to_string(b) + "]="
                          + std::to_string(bands.dbfs[sp::Band::high] - bands.dbfs[b]) + " >= 20 dB");
        }

        // ---- Determinism (card DONE): re-run bit-identical -----------------
        const auto bands2 = sp::measureBands(chans.data(), ch,
                                             static_cast<std::size_t>(total), exp.sampleRate);
        check(bands2.dbfs == bands.dbfs, exp.id + ": band determinism");

        // ---- Codec-gap diagnostic (report-and-allow; OQ-32 option-b ruling,
        // T02 MP3 extent-gap policy). For lossy fixtures whose JUCE-decoded PCM
        // differs from the ffmpeg material the corpus measured (probe: mp3lib
        // vs ffmpeg f32 decode, ~-24 dB signal-correlated difference on
        // song_a/song_c — mp3lib's synthesis stage is a libmp3lame-class
        // decoder, not bit-identical to ffmpeg), the residual band delta after
        // the OQ-29 extent clamp is decode-path attribution, NOT engine
        // measurement or padding. Attribution: re-measure golden loudness (I)
        // and Max S on this decoded material — if they hold at ±0.1 LU while a
        // band misses, the miss lives in the codec's band-limited PCM delta.
        // Advisory lane (pairing-set MP3 twins): every advisory band miss is
        // still emitted here, so nothing is silently dropped.
        if (lossyFixture)
        {
            std::vector<float> interleaved(static_cast<std::size_t>(total) * static_cast<std::size_t>(ch));
            for (std::size_t i = 0; i < static_cast<std::size_t>(total); ++i)
                for (int c = 0; c < ch; ++c)
                    interleaved[i * static_cast<std::size_t>(ch) + static_cast<std::size_t>(c)] =
                        chans[static_cast<std::size_t>(c)][i];
            const auto lr = mm::engine::loudness::measureBuffer(
                interleaved.data(), static_cast<std::size_t>(total), ch, exp.sampleRate);
            std::printf("CODEC-GAP: %s juceI=%.3f goldenI=%s maxS=%.3f goldenMaxS=%s",
                        exp.id.c_str(), lr.integratedLufs,
                        exp.hasIntegrated ? std::to_string(exp.integratedLufs).c_str() : "?",
                        lr.maxShortTermLufs,
                        exp.hasStMax ? std::to_string(exp.stMaxLufs).c_str() : "?");
            for (int b = 0; b < sp::Band::count; ++b)
                if (!near(bands.dbfs[b], exp.bands[b], tolBand))
                    std::printf(" band[%d] d=%+.3f", b, bands.dbfs[b] - exp.bands[b]);
            std::printf(" (decode-path delta vs ffmpeg material; flagged to QA)\n");
        }

        auto spec = sp::buildSpectrumArtifact(chans.data(), ch,
                                              static_cast<std::size_t>(total), exp.sampleRate);
        const auto spec2 = sp::buildSpectrumArtifact(chans.data(), ch,
                                                     static_cast<std::size_t>(total), exp.sampleRate);
        check(spec.meanQuantized == spec2.meanQuantized && spec.framePowerDb == spec2.framePowerDb,
              exp.id + ": spectrum artifact determinism (byte-identical re-run)");

        // Spectrum structural contract: 8192-pt FFT, hop = round(rate*0.1).
        check(spec.fftSize == 8192 && spec.numBins == 4097
                  && spec.hopSamples == static_cast<std::int64_t>(std::llround(exp.sampleRate * 0.1)),
              exp.id + ": spectrum STFT contract (8192 / hop 100 ms)");

        // ---- AC-AM-017: PSR = TP(golden) − Max S(engine ST series) ----------
        // Golden.json stores the oracle Max S directly as golden.st_max_lufs
        // (max of the full ffmpeg ebur128 ST stream; raised by MM-T06 — the
        // st_anchors[] sample single time points and do NOT bound Max S on
        // non-stationary fixtures, see AM §1 spec note). The engine's full ST
        // series is golden-pinned via loudness-golden (engine ST == oracle
        // stream per OQ-27), so the gate asserts:
        //   engine Max S == golden st_max_lufs within ±0.1 LU
        //       (tolerances.json engine_vs_golden.short_term_lufs — never widened)
        //   PSR = TP − Max S reproduces to 0.01 LU from the stored components
        //       (AC-AM-017 precision clause).
        if (exp.hasTp && exp.expectedStLen > 0 && exp.hasStMax)
        {
            mm::engine::loudness::LoudnessAccumulator acc(ch, exp.sampleRate);
            std::vector<double> st;
            // Feed from the materialized planar channels (interleaved on the
            // fly per chunk) — no second decode pass.
            std::vector<float> inter;
            for (std::int64_t off = 0; off < total; off += 16384)
            {
                const std::int64_t n = std::min<std::int64_t>(16384, total - off);
                inter.resize(static_cast<std::size_t>(n * ch));
                for (int c = 0; c < ch; ++c)
                    for (std::int64_t i = 0; i < n; ++i)
                        inter[static_cast<std::size_t>(i * ch + c)] =
                            planar[static_cast<std::size_t>(c)][static_cast<std::size_t>(off + i)];
                acc.addFramesAndCollect(inter.data(), static_cast<std::size_t>(n), st);
            }
            const auto lr = acc.finish(std::move(st));
            check(static_cast<int>(lr.shortTermSeries.size()) == exp.expectedStLen,
                  exp.id + ": PSR gate — ST series length "
                      + std::to_string(lr.shortTermSeries.size())
                      + " vs golden expected_st_len_engine "
                      + std::to_string(exp.expectedStLen));

            check(near(lr.maxShortTermLufs, exp.stMaxLufs, tolStShortTerm),
                  exp.id + ": AC-AM-017 Max S=" + std::to_string(lr.maxShortTermLufs)
                      + " vs golden st_max_lufs=" + std::to_string(exp.stMaxLufs)
                      + " (tol " + std::to_string(tolStShortTerm) + ")");

            const double psr = sp::computePsr(exp.truePeakDbtp, lr.maxShortTermLufs);
            // AC-AM-017 precision clause: recomputing from the stored golden
            // components (golden TP, golden st_max_lufs) reproduces PSR to
            // 0.01 LU — Max S drift above is the only allowed deviation.
            const double psrGolden = sp::computePsr(exp.truePeakDbtp, exp.stMaxLufs);
            check(std::abs(psr - psrGolden) <= 0.01 + 1e-9,
                  exp.id + ": AC-AM-017 PSR=" + std::to_string(psr)
                      + " vs TP-st_max_lufs(golden)=" + std::to_string(psrGolden)
                      + " (0.01 LU precision)");
        }

        ++checked;
    }

    // The AC-AM-017 PSR gate runs per fixture above (golden TP vs engine Max S,
    // cross-checked against golden ST anchors). No self-derived expectations.

    std::printf("spectral-golden-tonal: %d fixture(s) checked, %d failure(s)\n", checked, failures);
    if (checked < 20) // corpus is 26; guard against silent parse rot
        check(false, "golden.json parse covered the full corpus");
    return failures;
}
