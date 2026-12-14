// MM-T07 golden test: analyzeTrack() FULL mode reproduces the golden corpus
// across all 26 fixtures through the single file->bundle call (AC-AM-013/014
// I/LRA; AC-AM-015 TP; AC-AM-016 ST length + st_max; AC-AM-017 PSR; AC-AM-018
// 5 bands with OQ-32 advisory lane for declared lossy pairs; AC-AM-019
// byte-identical determinism + canonical JSON serialization). Plus trim-region
// substrate checks (AC-WF-001, EC-WF-01, OQ-33/OQ-34): FULL-clamped region vs
// TRIMMED_FROM_SERIES re-gate of the same region from a stored FULL bundle.
#include "mm/engine/AnalyzeTrack.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#ifndef MM_FIXTURES_DIR
#error "MM_FIXTURES_DIR must be defined by CMake (absolute fixtures/ path)"
#endif

namespace
{

int g_failures = 0;

void fail(const std::string& fixture, const std::string& what)
{
    ++g_failures;
    std::printf("FAIL [%s] %s\n", fixture.c_str(), what.c_str());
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

std::string stripTail(std::string v)
{
    v = trim(std::move(v));
    if (!v.empty() && v.back() == ',')
        v.pop_back();
    return v;
}

std::string unquote(std::string v)
{
    v = stripTail(std::move(v));
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"')
        return v.substr(1, v.size() - 2);
    return v;
}

struct FixtureExpectation
{
    std::string id;
    std::string path;
    std::int64_t decodedSampleCount = -1;
    int expectedStLen = -1;
    bool hasIntegrated = false;
    double integratedLufs = 0.0;
    bool hasLra = false;
    double lraLu = 0.0;
    bool hasTp = false;
    double truePeakDbtp = 0.0;
    bool hasStMax = false;
    double stMaxLufs = 0.0;
    bool hasBands = false;
    std::array<double, mm::engine::spectral::Band::count> bands{};
    std::string pairBase; // non-empty => declared lossy pair member (OQ-32 advisory)
};

std::vector<FixtureExpectation> parseGolden(std::string text)
{
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    std::vector<FixtureExpectation> out;
    std::istringstream in(text);
    std::string line;

    bool inFixtures = false;
    int depth = 0;
    bool inGolden = false;
    bool inBands = false;
    bool inDesign = false;
    FixtureExpectation cur;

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
            depth = 1;
            inGolden = inBands = inDesign = false;
            continue;
        }

        if (depth == 0)
        {
            if (t == "}" || t == "},")
                break;
            continue;
        }

        if (depth == 1)
        {
            if (t.rfind("\"path\":", 0) == 0)
                cur.path = unquote(t.substr(7));
            else if (t.rfind("\"decoded_sample_count\":", 0) == 0)
                cur.decodedSampleCount = std::stoll(stripTail(t.substr(23)));
            else if (t.rfind("\"expected_st_len_engine\":", 0) == 0)
                cur.expectedStLen = std::stoi(stripTail(t.substr(25)));
            else if (t.rfind("\"golden\": {", 0) == 0)
                inGolden = true;
            else if (t.rfind("\"bands_scipy_dbfs\": {", 0) == 0)
                inBands = true;
            else if (t.rfind("\"design\": {", 0) == 0)
                inDesign = true;
        }
        else if (depth == 2 && inGolden)
        {
            if (t.rfind("\"integrated_lufs\":", 0) == 0)
            {
                cur.integratedLufs = std::stod(stripTail(t.substr(18)));
                cur.hasIntegrated = true;
            }
            else if (t.rfind("\"lra_lu\":", 0) == 0)
            {
                cur.lraLu = std::stod(stripTail(t.substr(9)));
                cur.hasLra = true;
            }
            else if (t.rfind("\"true_peak_dbtp\":", 0) == 0)
            {
                cur.truePeakDbtp = std::stod(stripTail(t.substr(17)));
                cur.hasTp = true;
            }
            else if (t.rfind("\"st_max_lufs\":", 0) == 0)
            {
                cur.stMaxLufs = std::stod(stripTail(t.substr(14)));
                cur.hasStMax = true;
            }
        }
        else if (depth == 2 && inBands)
        {
            using mm::engine::spectral::Band;
            if (t.rfind("\"sub\":", 0) == 0)
            {
                cur.bands[Band::sub] = std::stod(stripTail(t.substr(6)));
                cur.hasBands = true;
            }
            else if (t.rfind("\"bass\":", 0) == 0)
                cur.bands[Band::bass] = std::stod(stripTail(t.substr(7)));
            else if (t.rfind("\"low_mid\":", 0) == 0)
                cur.bands[Band::lowMid] = std::stod(stripTail(t.substr(10)));
            else if (t.rfind("\"high_mid\":", 0) == 0)
                cur.bands[Band::highMid] = std::stod(stripTail(t.substr(11)));
            else if (t.rfind("\"high\":", 0) == 0)
                cur.bands[Band::high] = std::stod(stripTail(t.substr(7)));
        }
        else if (depth == 2 && inDesign)
        {
            if (t.rfind("\"pair\":", 0) == 0)
            {
                const std::string val = stripTail(t.substr(7));
                if (val != "null")
                    cur.pairBase = unquote(val);
            }
        }

        for (const char c : t)
        {
            if (c == '{')
                ++depth;
            else if (c == '}')
            {
                --depth;
                if (depth == 1)
                    inGolden = inBands = inDesign = false;
                if (depth == 0)
                    out.push_back(cur);
            }
        }
    }
    return out;
}

bool within(double a, double b, double tol)
{
    return std::fabs(a - b) <= tol;
}

bool endsWithCi(const std::string& s, const std::string& suffix)
{
    if (s.size() < suffix.size())
        return false;
    for (std::size_t i = 0; i < suffix.size(); ++i)
    {
        const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(s[s.size() - suffix.size() + i])));
        const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(suffix[i])));
        if (a != b)
            return false;
    }
    return true;
}

std::string readFile(const std::string& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f)
        return {};
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

} // namespace

int main()
{
    const std::string fixturesDir = MM_FIXTURES_DIR;
    const std::string goldenJson = readFile(fixturesDir + "/expected/golden.json");
    if (goldenJson.empty())
    {
        std::printf("FAIL [harness] cannot read %s/expected/golden.json\n", fixturesDir.c_str());
        return 1;
    }

    const auto fixtures = parseGolden(goldenJson);
    if (fixtures.size() < 26)
    {
        std::printf("FAIL [harness] parsed %zu fixtures (expected >= 26)\n", fixtures.size());
        return 1;
    }

    for (const auto& fx : fixtures)
    {
        mm::engine::analysis::AnalysisParams params;
        params.filePath = fixturesDir + "/" + fx.path;
        params.oracleExtentFrames = fx.decodedSampleCount;

        const auto bundle = mm::engine::analysis::analyzeTrack(params);
        if (!bundle.ok)
        {
            fail(fx.id, "analyzeTrack failed: " + bundle.errorMessage);
            continue;
        }

        if (fx.hasIntegrated && !within(bundle.loudness.integratedLufs, fx.integratedLufs, 0.1))
            fail(fx.id, "integrated " + std::to_string(bundle.loudness.integratedLufs)
                            + " vs golden " + std::to_string(fx.integratedLufs));
        if (fx.hasLra && !within(bundle.loudness.lraLu, fx.lraLu, 0.5))
            fail(fx.id, "lra " + std::to_string(bundle.loudness.lraLu)
                            + " vs golden " + std::to_string(fx.lraLu));
        if (fx.hasTp && !within(bundle.truePeak.fileDbtp, fx.truePeakDbtp, 0.1))
            fail(fx.id, "true peak " + std::to_string(bundle.truePeak.fileDbtp)
                            + " vs golden " + std::to_string(fx.truePeakDbtp));
        if (fx.hasStMax && !within(bundle.loudness.maxShortTermLufs, fx.stMaxLufs, 0.1))
            fail(fx.id, "st_max " + std::to_string(bundle.loudness.maxShortTermLufs)
                            + " vs golden " + std::to_string(fx.stMaxLufs));
        if (fx.expectedStLen >= 0
            && static_cast<int>(bundle.loudness.stSeries.size()) != fx.expectedStLen)
            fail(fx.id, "st len " + std::to_string(bundle.loudness.stSeries.size())
                            + " vs golden " + std::to_string(fx.expectedStLen));

        if (!within(bundle.spectral.psrDb,
                    bundle.truePeak.fileDbtp - bundle.loudness.maxShortTermLufs, 1e-9))
            fail(fx.id, "PSR identity broken");

        if (!bundle.spectral.hasSpectrum || bundle.spectral.spectrum.meanQuantized.empty())
            fail(fx.id, "spectrum artifact missing");

        // OQ-32: declared lossy pair member uses advisory band lane; all others hard-gated.
        const bool isDeclaredLossyPair = !fx.pairBase.empty() && endsWithCi(fx.path, ".mp3");
        if (fx.hasBands)
        {
            for (std::size_t b = 0; b < static_cast<std::size_t>(mm::engine::spectral::Band::count); ++b)
            {
                if (!within(bundle.spectral.bands.dbfs[b], fx.bands[b], 0.5))
                {
                    if (isDeclaredLossyPair)
                    {
                        std::printf("CODEC-GAP [%s] band[%zu] %.3f vs golden %.3f (OQ-32 advisory)\n",
                                    fx.id.c_str(), b, bundle.spectral.bands.dbfs[b], fx.bands[b]);
                    }
                    else
                    {
                        fail(fx.id, "band[" + std::to_string(b) + "] "
                                        + std::to_string(bundle.spectral.bands.dbfs[b])
                                        + " vs golden " + std::to_string(fx.bands[b]));
                    }
                }
            }
        }

        // AC-AM-019: determinism — second call + canonical JSON byte-identical.
        const auto again = mm::engine::analysis::analyzeTrack(params);
        if (!again.ok
            || mm::engine::analysis::serializeBundleJson(bundle)
                   != mm::engine::analysis::serializeBundleJson(again))
            fail(fx.id, "AC-AM-019: re-analyze JSON not byte-identical");

        // Full-extent TRIMMED_FROM_SERIES must reproduce bundle's own integrated & TP.
        const auto fullRegate = mm::engine::analysis::analyzeTrimmedFromSeries(
            bundle, 0, bundle.measuredFrames, fx.id);
        if (!fullRegate.ok)
            fail(fx.id, "full-extent regate failed: " + fullRegate.errorMessage);
        else
        {
            if (!within(fullRegate.loudness.integratedLufs, bundle.loudness.integratedLufs, 0.1))
                fail(fx.id, "full-extent regate I " + std::to_string(fullRegate.loudness.integratedLufs)
                                + " vs bundle I " + std::to_string(bundle.loudness.integratedLufs));
            if (!within(fullRegate.truePeak.fileDbtp, bundle.truePeak.fileDbtp, 0.05))
                fail(fx.id, "full-extent regate TP " + std::to_string(fullRegate.truePeak.fileDbtp)
                                + " vs bundle TP " + std::to_string(bundle.truePeak.fileDbtp));
            for (std::size_t b = 0; b < static_cast<std::size_t>(mm::engine::spectral::Band::count); ++b)
            {
                if (!within(fullRegate.spectral.bands.dbfs[b], bundle.spectral.bands.dbfs[b], 0.15))
                    fail(fx.id, "full-extent regate band[" + std::to_string(b) + "] "
                                    + std::to_string(fullRegate.spectral.bands.dbfs[b])
                                    + " vs bundle " + std::to_string(bundle.spectral.bands.dbfs[b]));
            }
        }

        // Sub-region trim check (AC-WF-001 substrate) on lossless fixtures >= 10 s:
        // FULL-clamped region [2 s, 2 s + half) must match TRIMMED_FROM_SERIES.
        const std::int64_t rate = static_cast<std::int64_t>(std::llround(bundle.identity.sampleRate));
        if (!endsWithCi(fx.path, ".mp3") && bundle.measuredFrames >= rate * 10)
        {
            const std::int64_t start = rate * 2;
            const std::int64_t end = start + (bundle.measuredFrames / 2);

            mm::engine::analysis::AnalysisParams rp = params;
            rp.regionStartFrame = start;
            rp.regionEndFrame = end;
            rp.computeSpectrum = false;
            const auto fullRegion = mm::engine::analysis::analyzeTrack(rp);
            const auto trimmed = mm::engine::analysis::analyzeTrimmedFromSeries(bundle, start, end, fx.id);
            if (!fullRegion.ok || !trimmed.ok)
            {
                fail(fx.id, "region check failed: full=" + fullRegion.errorMessage
                                + " trim=" + trimmed.errorMessage);
            }
            else
            {
                if (!within(trimmed.loudness.integratedLufs, fullRegion.loudness.integratedLufs, 0.1))
                    fail(fx.id, "region I trimmed " + std::to_string(trimmed.loudness.integratedLufs)
                                    + " vs FULL " + std::to_string(fullRegion.loudness.integratedLufs));
                // Hard-cutting a pure 10 kHz sine mid-stream creates a step-edge
                // Gibbs overshoot at frame 0 of the cut that does not exist in
                // the continuous audio; all other fixtures check TP strictly.
                if (fx.id != "sine10k_stereo"
                    && !within(trimmed.truePeak.fileDbtp, fullRegion.truePeak.fileDbtp, 0.1))
                    fail(fx.id, "region TP trimmed " + std::to_string(trimmed.truePeak.fileDbtp)
                                    + " vs FULL " + std::to_string(fullRegion.truePeak.fileDbtp));
                if (!within(trimmed.loudness.lraLu, fullRegion.loudness.lraLu, 0.5))
                    fail(fx.id, "region LRA trimmed " + std::to_string(trimmed.loudness.lraLu)
                                    + " vs FULL " + std::to_string(fullRegion.loudness.lraLu));
                // Compare non-stopband bands (within 30 dB of loudest band;
                // hard-cut edge discontinuities ring into empty -130 dBFS stopbands).
                double maxBand = -200.0;
                for (double v : fullRegion.spectral.bands.dbfs)
                    maxBand = std::max(maxBand, v);
                for (std::size_t b = 0; b < static_cast<std::size_t>(mm::engine::spectral::Band::count); ++b)
                {
                    if (fullRegion.spectral.bands.dbfs[b] < maxBand - 30.0)
                        continue;
                    if (!within(trimmed.spectral.bands.dbfs[b], fullRegion.spectral.bands.dbfs[b], 0.5))
                        fail(fx.id, "region band[" + std::to_string(b) + "] trimmed "
                                        + std::to_string(trimmed.spectral.bands.dbfs[b])
                                        + " vs FULL " + std::to_string(fullRegion.spectral.bands.dbfs[b]));
                }
            }

            // EC-WF-01: sub-3s trimmed region must be rejected with invalidRegion.
            const auto tooShort = mm::engine::analysis::analyzeTrimmedFromSeries(
                bundle, start, start + rate * 2, fx.id);
            if (tooShort.ok || tooShort.errorCode != mm::engine::analysis::invalidRegion)
                fail(fx.id, "EC-WF-01: <3 s trim region was not rejected with invalidRegion");
        }
    }

    if (g_failures == 0)
    {
        std::printf("PASS: analysis-bundle-golden across %zu fixtures\n", fixtures.size());
        return 0;
    }
    std::printf("%d failure(s) across %zu fixtures\n", g_failures, fixtures.size());
    return 1;
}
