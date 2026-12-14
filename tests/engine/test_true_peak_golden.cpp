// MM-T05 golden true-peak cross-check (label "golden"; AC-AM-015).
// Asserts engine truePeakDbtp() against fixtures/expected/golden.json
// golden.true_peak_dbtp for EVERY corpus fixture, tolerance ±0.1 dBTP from
// fixtures/expected/tolerances.json ("engine_vs_golden"). Truth source is the
// oracle corpus only (WORKER-DIRECTIVES SDD rule 2) — nothing re-derived here.
//
// AC-AM-015 second clause: the 0 dBFS square fixture must read >= +0.1 dBTP
// (overshoot detection), asserted against the engine value on
// square_1khz_0dbfs_stereo.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "mm/decoder/AudioFile.h"
#include "mm/engine/true_peak.h"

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

    struct FixtureExpectation
    {
        std::string id, path;
        double goldenTp = 1e300;   // sentinel: absent
        long long sampleCount = -1; // golden decoded_sample_count (oracle extent, OQ-29)
    };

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

    // Line-oriented scan of the machine-generated golden.json (same layout
    // assumptions as test_decoder_golden.cpp: sorted keys, CRLF stripped).
    // Depth tracking separates the fixture-level "true_peak_dbtp" inside the
    // nested "golden": { ... } block from the "cross_check": one — only the
    // golden block is measurement truth; cross-check values are advisory.
    std::vector<FixtureExpectation> parseGolden(std::string text)
    {
        text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());

        std::vector<FixtureExpectation> out;
        std::istringstream in(text);
        std::string line;

        bool inFixtures = false;
        FixtureExpectation cur;
        int depth = 0;                 // relative to the fixtures object
        int goldenDepth = -1;          // depth of the open "golden": { block, else -1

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
                goldenDepth = -1;
                const auto close = t.find('"', 1);
                cur.id = t.substr(1, close - 1);
            }
            else if (depth == 1)
            {
                if (t.rfind("\"golden\": {", 0) == 0)
                    goldenDepth = depth; // opens at this line's pre-depth
            }

            if (depth >= 2 && goldenDepth >= 0 && t.rfind("\"true_peak_dbtp\":", 0) == 0)
                cur.goldenTp = std::stod(numberTail(t.substr(std::string("\"true_peak_dbtp\":").size())));
            else if (depth == 1 && t.rfind("\"decoded_sample_count\":", 0) == 0)
                cur.sampleCount = std::stoll(numberTail(t.substr(std::string("\"decoded_sample_count\":").size())));
            else if (depth == 1 && t.rfind("\"path\":", 0) == 0)
            {
                const auto first = t.find('"', 8);
                const auto last = t.rfind('"');
                if (first != std::string::npos && last > first)
                    cur.path = t.substr(first + 1, last - first - 1);
            }

            const int prevDepth = depth;
            for (const char ch : t)
            {
                if (ch == '{') ++depth;
                else if (ch == '}') --depth;
            }
            if (goldenDepth >= 0 && depth <= goldenDepth)
                goldenDepth = -1;

            if (prevDepth == 1 && depth == 0)
            {
                if (!cur.path.empty() && cur.goldenTp < 1e299)
                    out.push_back(cur);
                cur = FixtureExpectation{};
            }
        }
        return out;
    }

    // Tolerance comes from the corpus table, never hard-coded here.
    double parseTpTolerance(const std::string& text)
    {
        const std::string key = "\"true_peak_dbtp\":";
        const auto eng = text.find("\"engine_vs_golden\"");
        if (eng == std::string::npos)
            return -1.0;
        const auto at = text.find(key, eng);
        if (at == std::string::npos)
            return -1.0;
        return std::stod(numberTail(text.substr(at + key.size())));
    }

    void runWindowConsistency(const std::string& root,
                              mm::decoder::AudioFormatManager& mgr,
                              const FixtureExpectation& exp)
    {
        using namespace mm::engine::loudness;

        mm::decoder::AudioFile f;
        mm::decoder::DecodeError err;
        if (!mgr.open(root + "/" + exp.path, f, &err))
            return; // already reported by the main loop

        // Measurement extent (OQ-29): golden gates measure over the oracle's
        // decoded_sample_count. The facade is clamped BEFORE any read so the
        // file pass and the tile pass see identical material; MP3 codec
        // padding past ffmpeg's trim (JUCE mp3lib reports Xing*1152 and shifts
        // ffmpeg's decode by 1105 frames) is a decoder artifact, not audio
        // material. Lossless fixtures: no-op clamp.
        f.setOracleExtent(exp.sampleCount);
        const auto whole = f.readWindow(0, f.info().numSamples);
        if (whole.frames != f.info().numSamples)
            return;

        // Measurement extent (OQ-29): windowed TP sees at most the oracle's
        // decoded_sample_count — warm-up history past that boundary is codec
        // padding, not track material. Lossless fixtures: no-op clamp.
        const std::int64_t measureFrames
            = exp.sampleCount > 0
                  ? std::min<std::int64_t>(whole.frames, exp.sampleCount)
                  : whole.frames;

        const std::size_t windowFrames = static_cast<std::size_t>(f.info().sampleRate * 0.1); // VZ tile ~100 ms
        const auto tiles = truePeakWindows(whole.samples.data(),
                                           static_cast<std::size_t>(measureFrames),
                                           f.info().channels, f.info().sampleRate,
                                           windowFrames);
        if (tiles.empty())
        {
            check(false, exp.id + ": per-window TP series non-empty");
            return;
        }

        // Series invariants: tile count exact, max over tiles == file TP to
        // 1e-9 dB (same FIR, same warm-up-free interior), and no tile may
        // exceed the whole-file TP by more than the warm-up prefix allowance —
        // asserted here as monotone sanity: max(tiles) >= file TP - 0.05 and
        // <= file TP + 0.05 on these fixtures (windowed FIR sees strictly a
        // subset of transitions; prefix leakage is bounded by the 13-frame
        // Hanning-sinc tail).
        const double fileTp = truePeakDbtp(whole.samples.data(),
                                           static_cast<std::size_t>(measureFrames),
                                           f.info().channels, f.info().sampleRate);
        const double maxTile = *std::max_element(tiles.begin(), tiles.end());

        check(tiles.size() == (static_cast<std::size_t>(measureFrames) + windowFrames - 1) / windowFrames,
              exp.id + ": tile count == ceil(frames/window)");
        check(std::abs(maxTile - fileTp) <= 0.05,
              exp.id + ": max per-window TP within 0.05 dB of file TP (got "
                  + std::to_string(maxTile) + " vs " + std::to_string(fileTp) + ")");
    }
} // namespace

int main()
{
    using namespace mm::decoder;

    const std::string root = MM_FIXTURES_DIR;
    std::ifstream goldenFile(root + "/expected/golden.json", std::ios::binary);
    if (!goldenFile)
    {
        std::printf("FAIL: golden corpus missing at %s/expected/golden.json\n", root.c_str());
        return 1;
    }
    const std::string text{std::istreambuf_iterator<char>{goldenFile},
                           std::istreambuf_iterator<char>{}};

    std::ifstream tolFile(root + "/expected/tolerances.json", std::ios::binary);
    const std::string tolText{std::istreambuf_iterator<char>{tolFile},
                              std::istreambuf_iterator<char>{}};
    const double tol = parseTpTolerance(tolText);
    if (!(tol > 0.0 && tol <= 0.1))
    {
        // Spec pins engine_vs_golden true_peak_dbtp at exactly 0.1 dB; a larger
        // value in the corpus table means tolerance widening -> refuse to run.
        std::printf("FAIL: golden.json tolerance table unusable (engine TP tol=%f)\n", tol);
        return 1;
    }

    const auto expectations = parseGolden(text);
    if (expectations.size() < 20) // corpus is 26 fixtures; guard parse rot
    {
        std::printf("FAIL: parsed only %zu fixtures from golden.json\n", expectations.size());
        return 1;
    }

    AudioFormatManager mgr;
    int checked = 0;
    bool squareSeen = false;

    for (const auto& exp : expectations)
    {
        AudioFile f;
        DecodeError err;
        if (!mgr.open(root + "/" + exp.path, f, &err))
        {
            check(false, "open golden fixture " + exp.path + " -> "
                             + decodeErrorCodeName(err.code) + ": " + err.message);
            continue;
        }

        const auto whole = f.readWindow(0, f.info().numSamples);
        if (whole.frames != f.info().numSamples || whole.samples.empty())
        {
            check(false, exp.id + ": full window read for TP");
            continue;
        }

        // AC-AM-015: |engine - golden| <= 0.1 dBTP (tolerance read from corpus).
        // Measurement extent (OQ-29): measure the oracle's decoded_sample_count,
        // not the codec-visible extent — MP3 padding past ffmpeg's trim is a
        // decoder artifact and its garbage tail can carry interpolated peaks
        // above the golden material's. Lossless fixtures: no-op clamp.
        const std::int64_t measureFrames
            = exp.sampleCount > 0
                  ? std::min<std::int64_t>(whole.frames, exp.sampleCount)
                  : whole.frames;
        const double tp = mm::engine::loudness::truePeakDbtp(
            whole.samples.data(), static_cast<std::size_t>(measureFrames),
            f.info().channels, f.info().sampleRate);
        check(std::abs(tp - exp.goldenTp) <= tol + 1e-9,
              exp.id + ": TP " + std::to_string(tp) + " dBTP within "
                  + std::to_string(tol) + " of golden " + std::to_string(exp.goldenTp));

        // AC-AM-015 overshoot clause (design note in golden.json): the 0 dBFS
        // square fixture must read >= +0.1 dBTP. Corpus id is square_0dbfs_stereo;
        // the on-disk file is audio/square_1khz_0dbfs_stereo.wav — match either
        // so the presence assertion can't false-fail on an id/filename collision.
        if (exp.id == "square_0dbfs_stereo" || exp.id == "square_1khz_0dbfs_stereo")
        {
            squareSeen = true;
            check(tp >= 0.1, exp.id + ": 0 dBFS square TP >= +0.1 dBTP (got "
                                 + std::to_string(tp) + ")");
        }

        runWindowConsistency(root, mgr, exp);
        ++checked;
    }

    check(squareSeen, "square_1khz_0dbfs_stereo fixture present in corpus parse");

    // AC-AM-019 determinism on the TP path: re-measure one fixture, bit-exact.
    {
        AudioFile f;
        DecodeError err;
        if (mgr.open(root + "/audio/square_1khz_0dbfs_stereo.wav", f, &err))
        {
            const auto whole = f.readWindow(0, f.info().numSamples);
            const double a = mm::engine::loudness::truePeakDbtp(
                whole.samples.data(), static_cast<std::size_t>(whole.frames),
                f.info().channels, f.info().sampleRate);
            const double b = mm::engine::loudness::truePeakDbtp(
                whole.samples.data(), static_cast<std::size_t>(whole.frames),
                f.info().channels, f.info().sampleRate);
            check(std::memcmp(&a, &b, sizeof(double)) == 0,
                  "TP re-measure bit-identical (AC-AM-019 path)");

            const auto t1 = mm::engine::loudness::truePeakWindows(
                whole.samples.data(), static_cast<std::size_t>(whole.frames),
                f.info().channels, f.info().sampleRate, 4800);
            const auto t2 = mm::engine::loudness::truePeakWindows(
                whole.samples.data(), static_cast<std::size_t>(whole.frames),
                f.info().channels, f.info().sampleRate, 4800);
            check(t1 == t2, "per-window TP re-measure bit-identical (AC-AM-019 path)");
        }
        else
        {
            check(false, "open square fixture for determinism check");
        }
    }

    std::printf("true-peak-golden: %d fixture(s) checked, tol %.2f dBTP, %d failure(s)\n",
                checked, tol, failures);
    return failures;
}
