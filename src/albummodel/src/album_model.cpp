// src/albummodel — MM-T12 + MM-T19a + MM-T30 implementation.
#include "mm/albummodel/AlbumModel.h"

#include "mm/engine/AnalyzeTrack.h"
#include "mm/scan/Scan.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>
#include <sstream>
#include <unordered_set>

namespace mm::albummodel
{
namespace
{
namespace fs = std::filesystem;

TrackMetrics fromMeasurementRow(const store::MeasurementRow& m,
                                const std::optional<store::VariantRow>& v)
{
    TrackMetrics tm;
    tm.valid = (m.status == "ok");
    tm.integratedLufs = m.integratedLufs;
    tm.lraLu = m.lraLu.value_or(0.0);
    tm.truePeakDbtp = m.truePeakDbtp;
    tm.samplePeakDbfs = m.samplePeakDbfs.value_or(m.truePeakDbtp);
    tm.psrDb = m.psrDb.value_or(0.0);
    tm.maxShortTermLufs = m.stMaxLufs.value_or(-99.9);
    tm.bandsDb[0] = m.bandSub.value_or(-200.0);
    tm.bandsDb[1] = m.bandBass.value_or(-200.0);
    tm.bandsDb[2] = m.bandLowmid.value_or(-200.0);
    tm.bandsDb[3] = m.bandHighmid.value_or(-200.0);
    tm.bandsDb[4] = m.bandHigh.value_or(-200.0);
    if (v.has_value())
    {
        tm.durationSeconds = static_cast<double>(v->durationMs.value_or(0)) / 1000.0;
        tm.sampleRate = static_cast<int>(v->sampleRate.value_or(48000));
        tm.channels = static_cast<int>(v->channels.value_or(2));
    }
    return tm;
}

TrackMetrics fromBundle(const engine::analysis::MeasurementBundle& b)
{
    TrackMetrics tm;
    tm.valid = b.ok;
    tm.integratedLufs = b.loudness.integratedLufs;
    tm.lraLu = b.loudness.lraLu;
    tm.truePeakDbtp = b.truePeak.fileDbtp;
    tm.samplePeakDbfs = b.truePeak.samplePeakDbfs;
    tm.psrDb = b.spectral.psrDb;
    tm.maxShortTermLufs = b.loudness.maxShortTermLufs;
    for (int i = 0; i < 5; ++i)
        tm.bandsDb[static_cast<std::size_t>(i)] = b.spectral.bands.dbfs[static_cast<std::size_t>(i)];
    tm.durationSeconds = b.durationSeconds;
    tm.sampleRate = static_cast<int>(std::llround(b.identity.sampleRate));
    tm.channels = b.identity.channels;
    return tm;
}

std::string refSettingKey(std::int64_t albumId)
{
    return "album_refs_" + std::to_string(albumId);
}

// Simple deterministic line-oriented serialization for per-album references so
// references persist across restart without touching main album tables.
std::string serializeReferences(const std::vector<ReferenceEntry>& refs)
{
    std::ostringstream oss;
    for (const auto& r : refs)
    {
        oss << r.id << '|'
            << (r.enabled ? 1 : 0) << '|'
            << r.integratedLufs << '|'
            << r.lraLu << '|'
            << r.psrDb << '|'
            << r.truePeakDbtp << '|'
            << r.bandsDb[0] << ',' << r.bandsDb[1] << ',' << r.bandsDb[2] << ','
            << r.bandsDb[3] << ',' << r.bandsDb[4] << '|';
        for (std::size_t i = 0; i < r.spectrum256.size(); ++i)
        {
            if (i > 0) oss << ',';
            oss << r.spectrum256[i];
        }
        oss << '|' << r.name << '|' << r.sourcePath << '\n';
    }
    return oss.str();
}

std::vector<ReferenceEntry> deserializeReferences(const std::string& raw)
{
    std::vector<ReferenceEntry> out;
    std::istringstream iss(raw);
    std::string line;
    while (std::getline(iss, line))
    {
        if (line.empty())
            continue;
        std::vector<std::string> parts;
        std::size_t start = 0;
        for (int f = 0; f < 9; ++f)
        {
            const auto bar = line.find('|', start);
            if (bar == std::string::npos)
                break;
            parts.push_back(line.substr(start, bar - start));
            start = bar + 1;
        }
        if (parts.size() < 9)
            continue;
        parts.push_back(line.substr(start));

        try
        {
            ReferenceEntry r;
            r.id = std::stoll(parts[0]);
            r.enabled = (parts[1] == "1");
            r.integratedLufs = std::stod(parts[2]);
            r.lraLu = std::stod(parts[3]);
            r.psrDb = std::stod(parts[4]);
            r.truePeakDbtp = std::stod(parts[5]);
            {
                std::istringstream bs(parts[6]);
                std::string tok;
                int idx = 0;
                while (std::getline(bs, tok, ',') && idx < 5)
                    r.bandsDb[static_cast<std::size_t>(idx++)] = std::stod(tok);
            }
            if (!parts[7].empty())
            {
                std::istringstream ss(parts[7]);
                std::string tok;
                while (std::getline(ss, tok, ','))
                    r.spectrum256.push_back(static_cast<std::uint16_t>(std::stoi(tok)));
            }
            r.name = parts[8];
            r.sourcePath = parts[9];
            std::error_code ec;
            const std::u8string u8(reinterpret_cast<const char8_t*>(r.sourcePath.data()), r.sourcePath.size());
            r.missing = !r.sourcePath.empty() && !fs::exists(fs::path(u8), ec);
            out.push_back(std::move(r));
        }
        catch (...)
        {
        }
    }
    return out;
}

void saveReferences(store::Store& store, const AlbumSnapshot& snap)
{
    store.settingSet(refSettingKey(snap.albumId), serializeReferences(snap.references));
}

int formatRank(const std::string& fmt)
{
    if (fmt == "wav") return 0;
    if (fmt == "flac") return 1;
    if (fmt == "aiff") return 2;
    if (fmt == "mp3") return 3;
    return 9;
}

} // namespace

TargetValidationResult validateCustomTargetInput(const std::string& rawText)
{
    TargetValidationResult r;
    std::string s = rawText;
    // Normalize Unicode minus (U+2212) to ASCII '-'
    for (std::size_t pos = 0; (pos = s.find("\xE2\x88\x92", pos)) != std::string::npos;)
        s.replace(pos, 3, "-");

    // Trim whitespace
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
        s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
        s.pop_back();

    if (s.empty())
    {
        r.errorMessage = "Enter a target between -40.0 and 0.0 LUFS";
        return r;
    }

    char* endPtr = nullptr;
    const double val = std::strtod(s.c_str(), &endPtr);
    if (endPtr == s.c_str() || *endPtr != '\0' || !std::isfinite(val))
    {
        r.errorMessage = "Invalid number (expected -40.0 to 0.0 LUFS)";
        return r;
    }
    if (val < -40.0 || val > 0.0)
    {
        r.errorMessage = "Target must be between -40.0 and 0.0 LUFS";
        return r;
    }
    r.ok = true;
    r.parsedValue = val;
    return r;
}

std::string recomputeTrackTrimFromSeries(TrackView& tv)
{
    if (!tv.hasTrim())
    {
        tv.trimmed = TrackMetrics{};
        tv.active = tv.full;
        return {};
    }
    if (!tv.series.has_value() || !tv.full.valid)
        return "No stored series available for trim recomputation";

    store::MeasurementRow mr;
    mr.status = "ok";
    mr.integratedLufs = tv.full.integratedLufs;
    mr.lraLu = tv.full.lraLu;
    mr.truePeakDbtp = tv.full.truePeakDbtp;
    mr.samplePeakDbfs = tv.full.samplePeakDbfs;
    mr.psrDb = tv.full.psrDb;
    mr.stMaxLufs = tv.full.maxShortTermLufs;
    mr.bandSub = tv.full.bandsDb[0];
    mr.bandBass = tv.full.bandsDb[1];
    mr.bandLowmid = tv.full.bandsDb[2];
    mr.bandHighmid = tv.full.bandsDb[3];
    mr.bandHigh = tv.full.bandsDb[4];

    const auto fullBundle = scan::seriesRowToBundle(mr, *tv.series);
    const double sr = fullBundle.identity.sampleRate > 0.0 ? fullBundle.identity.sampleRate : 48000.0;
    const std::int64_t totalFrames = fullBundle.measuredFrames;

    const std::int64_t startFrame = static_cast<std::int64_t>(
        std::llround((static_cast<double>(tv.trimInMs.value_or(0)) / 1000.0) * sr));
    const std::int64_t outTrimFrames = static_cast<std::int64_t>(
        std::llround((static_cast<double>(tv.trimOutMs.value_or(0)) / 1000.0) * sr));
    const std::int64_t endFrame = totalFrames - outTrimFrames;

    const auto trimmedBundle = engine::analysis::analyzeTrimmedFromSeries(
        fullBundle, startFrame, endFrame, std::to_string(tv.trackId));
    if (!trimmedBundle.ok)
        return trimmedBundle.errorMessage;

    tv.trimmed = fromBundle(trimmedBundle);
    tv.active = tv.trimAbShowingFull ? tv.full : tv.trimmed;
    return {};
}

void AlbumSnapshot::recompute()
{
    stats.totalTracks = static_cast<int>(tracks.size());
    stats.includedTracks = 0;
    stats.excludedTracks = 0;
    stats.missingTracks = 0;

    double sumLufs = 0.0;
    double sumLra = 0.0;
    double sumPsr = 0.0;
    double minLufs = std::numeric_limits<double>::infinity();
    double maxLufs = -std::numeric_limits<double>::infinity();
    std::array<double, 5> bandSums = { 0.0, 0.0, 0.0, 0.0, 0.0 };
    std::array<int, 5> bandCounts = { 0, 0, 0, 0, 0 };

    for (auto& t : tracks)
    {
        // Step 1: resolve active trim version per track (EC-WF-04)
        if (t.hasTrim() && !t.trimAbShowingFull && t.trimmed.valid)
            t.active = t.trimmed;
        else
            t.active = t.full;

        if (t.missing)
        {
            ++stats.missingTracks;
            continue;
        }
        if (t.excluded)
            ++stats.excludedTracks;

        const bool isExcludedNow = t.excluded && !abExcludeOff;
        if (isExcludedNow || !t.active.valid)
            continue;

        // Ignore silence floor tracks only? No, keep measurable tracks; include all valid.
        ++stats.includedTracks;
        sumLufs += t.active.integratedLufs;
        sumLra += t.active.lraLu;
        sumPsr += t.active.psrDb;
        minLufs = std::min(minLufs, t.active.integratedLufs);
        maxLufs = std::max(maxLufs, t.active.integratedLufs);

        for (int b = 0; b < 5; ++b)
        {
            const double bv = t.active.bandsDb[static_cast<std::size_t>(b)];
            if (bv > -199.5)
            {
                bandSums[static_cast<std::size_t>(b)] += bv;
                ++bandCounts[static_cast<std::size_t>(b)];
            }
        }
    }

    if (stats.includedTracks > 0)
    {
        stats.valid = true;
        stats.meanIntegratedLufs = sumLufs / static_cast<double>(stats.includedTracks);
        stats.minIntegratedLufs = minLufs;
        stats.maxIntegratedLufs = maxLufs;
        stats.spreadLu = std::max(0.0, maxLufs - minLufs);
        stats.meanLraLu = sumLra / static_cast<double>(stats.includedTracks);
        stats.meanPsrDb = sumPsr / static_cast<double>(stats.includedTracks);
        for (int b = 0; b < 5; ++b)
        {
            const auto idx = static_cast<std::size_t>(b);
            stats.bandMeansDb[idx] = bandCounts[idx] > 0
                                         ? bandSums[idx] / static_cast<double>(bandCounts[idx])
                                         : -200.0;
        }
        stats.targetLufs = stats.hasCustomTarget ? stats.customTargetLufs : stats.meanIntegratedLufs;
    }
    else
    {
        stats.valid = false;
        stats.meanIntegratedLufs = -99.9;
        stats.minIntegratedLufs = -99.9;
        stats.maxIntegratedLufs = -99.9;
        stats.spreadLu = 0.0;
        stats.meanLraLu = 0.0;
        stats.meanPsrDb = 0.0;
        stats.bandMeansDb.fill(-200.0);
        stats.targetLufs = stats.hasCustomTarget ? stats.customTargetLufs : -99.9;
    }

    // Step 2: per-track deltas relative to resolved Target & band means
    for (auto& t : tracks)
    {
        if (t.active.valid && (stats.valid || stats.hasCustomTarget))
            t.gainOffsetLu = t.active.integratedLufs - stats.targetLufs;
        else
            t.gainOffsetLu = 0.0;

        for (int b = 0; b < 5; ++b)
        {
            const auto idx = static_cast<std::size_t>(b);
            if (t.active.valid && stats.valid && stats.bandMeansDb[idx] > -199.5
                && t.active.bandsDb[idx] > -199.5)
                t.bandDeltasDb[idx] = t.active.bandsDb[idx] - stats.bandMeansDb[idx];
            else
                t.bandDeltasDb[idx] = 0.0;
        }
    }

    // Step 3: reference deltas (references NEVER feed into stats — AC-CC-003/004)
    for (auto& r : references)
    {
        if (stats.valid)
        {
            r.deltaLufs = stats.targetLufs - r.integratedLufs;
            r.deltaPsrDb = stats.meanPsrDb - r.psrDb;
            r.deltaBassDb = stats.bandMeansDb[1] - r.bandsDb[1];
            r.deltaSubDb = stats.bandMeansDb[0] - r.bandsDb[0];
        }
        else
        {
            r.deltaLufs = r.deltaPsrDb = r.deltaBassDb = r.deltaSubDb = 0.0;
        }
    }

    // Step 4: Genre averages & per-track genre LUFS comparison
    genreSummaries.clear();
    struct GenreAccum
    {
        std::string displayGenre;
        int totalCount = 0;
        int includedCount = 0;
        double sumIncluded = 0.0;
        double minInc = std::numeric_limits<double>::infinity();
        double maxInc = -std::numeric_limits<double>::infinity();
        int fallbackValidCount = 0;
        double sumFallback = 0.0;
        double minFallback = std::numeric_limits<double>::infinity();
        double maxFallback = -std::numeric_limits<double>::infinity();
    };
    std::unordered_map<std::string, GenreAccum> groups;
    for (const auto& t : tracks)
    {
        const std::string key = normalizeGenreKey(t.genre);
        if (key.empty())
            continue;
        auto& g = groups[key];
        if (g.displayGenre.empty())
            g.displayGenre = t.genre;
        ++g.totalCount;
        if (!t.missing && t.active.valid)
        {
            ++g.fallbackValidCount;
            g.sumFallback += t.active.integratedLufs;
            g.minFallback = std::min(g.minFallback, t.active.integratedLufs);
            g.maxFallback = std::max(g.maxFallback, t.active.integratedLufs);

            const bool isExcludedNow = t.excluded && !abExcludeOff;
            if (!isExcludedNow)
            {
                ++g.includedCount;
                g.sumIncluded += t.active.integratedLufs;
                g.minInc = std::min(g.minInc, t.active.integratedLufs);
                g.maxInc = std::max(g.maxInc, t.active.integratedLufs);
            }
        }
    }

    std::unordered_map<std::string, GenreAverageSummary> summaryByKey;
    for (const auto& [key, acc] : groups)
    {
        GenreAverageSummary s;
        s.genre = acc.displayGenre;
        s.trackCount = acc.totalCount;
        s.includedCount = acc.includedCount;
        if (acc.includedCount > 0)
        {
            s.albumMeanLufs = acc.sumIncluded / static_cast<double>(acc.includedCount);
            s.minLufs = acc.minInc;
            s.maxLufs = acc.maxInc;
            s.spreadLu = std::max(0.0, s.maxLufs - s.minLufs);
        }
        else if (acc.fallbackValidCount > 0)
        {
            s.albumMeanLufs = acc.sumFallback / static_cast<double>(acc.fallbackValidCount);
            s.minLufs = acc.minFallback;
            s.maxLufs = acc.maxFallback;
            s.spreadLu = std::max(0.0, s.maxLufs - s.minLufs);
        }

        if (const auto lit = libraryGenreStats.find(key); lit != libraryGenreStats.end() && lit->second.trackCount > 0)
        {
            s.hasLibraryAvg = true;
            s.libraryTrackCount = lit->second.trackCount;
            s.libraryMeanLufs = lit->second.meanLufs;
        }
        if (const auto bench = lookupGenreBenchmark(acc.displayGenre); bench.has_value())
        {
            s.hasReferenceLufs = true;
            s.referenceLufs = bench->referenceLufs;
        }
        summaryByKey[key] = s;
        genreSummaries.push_back(s);
    }

    std::sort(genreSummaries.begin(), genreSummaries.end(),
              [](const GenreAverageSummary& a, const GenreAverageSummary& b)
              {
                  if (a.trackCount != b.trackCount)
                      return a.trackCount > b.trackCount;
                  return normalizeGenreKey(a.genre) < normalizeGenreKey(b.genre);
              });

    for (auto& t : tracks)
    {
        t.hasGenreComparison = false;
        t.genreAvgLufs = -99.9;
        t.genreDeltaLu = 0.0;
        t.hasGenreRef = false;
        t.genreRefLufs = -99.9;
        t.genreRefDeltaLu = 0.0;
        t.genrePeerCount = 0;
        t.genreAvgFromBenchmark = false;

        const std::string key = normalizeGenreKey(t.genre);
        if (key.empty() || t.missing || !t.active.valid)
            continue;

        const auto it = summaryByKey.find(key);
        if (it == summaryByKey.end())
            continue;
        const GenreAverageSummary& s = it->second;

        if (s.hasReferenceLufs)
        {
            t.hasGenreRef = true;
            t.genreRefLufs = s.referenceLufs;
            t.genreRefDeltaLu = t.active.integratedLufs - s.referenceLufs;
        }

        if (genreCompareBasis == GenreCompareBasis::industryBenchmark)
        {
            if (s.hasReferenceLufs)
            {
                t.genreAvgLufs = s.referenceLufs;
                t.genreAvgFromBenchmark = true;
                t.genrePeerCount = 0;
            }
            else if (s.albumMeanLufs > -99.0)
            {
                t.genreAvgLufs = s.albumMeanLufs;
                t.genrePeerCount = s.includedCount;
            }
        }
        else if (genreCompareBasis == GenreCompareBasis::albumGenreOnly)
        {
            if (s.albumMeanLufs > -99.0)
            {
                t.genreAvgLufs = s.albumMeanLufs;
                t.genrePeerCount = s.includedCount;
            }
        }
        else
        {
            // Auto: use album peer average (>=2 included peers) -> library average (>=2) -> benchmark -> album single track
            if (s.includedCount >= 2 && s.albumMeanLufs > -99.0)
            {
                t.genreAvgLufs = s.albumMeanLufs;
                t.genrePeerCount = s.includedCount;
            }
            else if (s.hasLibraryAvg && s.libraryTrackCount >= 2 && s.libraryMeanLufs > -99.0)
            {
                t.genreAvgLufs = s.libraryMeanLufs;
                t.genrePeerCount = s.libraryTrackCount;
            }
            else if (s.hasReferenceLufs)
            {
                t.genreAvgLufs = s.referenceLufs;
                t.genreAvgFromBenchmark = true;
                t.genrePeerCount = 0;
            }
            else if (s.albumMeanLufs > -99.0)
            {
                t.genreAvgLufs = s.albumMeanLufs;
                t.genrePeerCount = s.includedCount;
            }
        }

        if (t.genreAvgLufs > -99.0)
        {
            t.hasGenreComparison = true;
            t.genreDeltaLu = t.active.integratedLufs - t.genreAvgLufs;
        }
    }
}

const std::vector<GenreBenchmark>& stockGenreBenchmarks()
{
    static const std::vector<GenreBenchmark> kBenchmarks = {
        { "EDM / Dance",           -8.0,  "-6.5 to -9.5 LUFS" },
        { "Metal",                 -8.5,  "-7.0 to -10.0 LUFS" },
        { "Electronic",            -9.0,  "-7.5 to -11.0 LUFS" },
        { "Hip-Hop / Rap",         -9.5,  "-8.0 to -11.0 LUFS" },
        { "Pop",                   -10.0, "-8.5 to -11.5 LUFS" },
        { "Rock",                  -11.0, "-9.5 to -12.5 LUFS" },
        { "R&B / Soul",            -11.5, "-10.0 to -13.0 LUFS" },
        { "Country",               -11.5, "-10.0 to -13.0 LUFS" },
        { "Indie / Alternative",   -12.0, "-10.5 to -13.5 LUFS" },
        { "Funk / Disco",          -12.0, "-10.5 to -13.5 LUFS" },
        { "Lo-Fi / Chill",         -13.5, "-12.0 to -15.0 LUFS" },
        { "Folk / Acoustic",       -14.0, "-12.5 to -16.0 LUFS" },
        { "Ambient",               -15.0, "-13.5 to -18.0 LUFS" },
        { "Jazz",                  -15.5, "-14.0 to -18.0 LUFS" },
        { "Cinematic / Soundtrack",-16.0, "-14.0 to -20.0 LUFS" },
        { "Classical",             -18.0, "-16.0 to -24.0 LUFS" },
    };
    return kBenchmarks;
}

std::string normalizeGenreKey(const std::string& rawGenre)
{
    std::string out;
    out.reserve(rawGenre.size());
    bool prevSpace = false;
    for (unsigned char ch : rawGenre)
    {
        if (std::isspace(ch))
        {
            if (!out.empty() && !prevSpace)
            {
                out.push_back(' ');
                prevSpace = true;
            }
            continue;
        }
        prevSpace = false;
        out.push_back(static_cast<char>(std::tolower(ch)));
    }
    if (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

std::optional<GenreBenchmark> lookupGenreBenchmark(const std::string& rawGenre)
{
    const std::string key = normalizeGenreKey(rawGenre);
    if (key.empty())
        return std::nullopt;

    const auto& list = stockGenreBenchmarks();
    for (const auto& b : list)
    {
        if (normalizeGenreKey(b.name) == key)
            return b;
    }

    auto findByPrefix = [&](const char* canonicalName) -> std::optional<GenreBenchmark>
    {
        for (const auto& b : list)
            if (std::string(b.name) == canonicalName)
                return b;
        return std::nullopt;
    };

    if (key.find("edm") != std::string::npos || key.find("dance") != std::string::npos
        || key.find("house") != std::string::npos || key.find("techno") != std::string::npos
        || key.find("trance") != std::string::npos || key.find("dubstep") != std::string::npos
        || key.find("drum and bass") != std::string::npos || key == "dnb")
        return findByPrefix("EDM / Dance");
    if (key.find("metal") != std::string::npos || key.find("hardcore") != std::string::npos
        || key.find("punk") != std::string::npos)
        return findByPrefix("Metal");
    if (key.find("electr") != std::string::npos || key.find("synth") != std::string::npos)
        return findByPrefix("Electronic");
    if (key.find("hip") != std::string::npos || key.find("rap") != std::string::npos
        || key.find("trap") != std::string::npos)
        return findByPrefix("Hip-Hop / Rap");
    if (key.find("pop") != std::string::npos)
        return findByPrefix("Pop");
    if (key.find("indie") != std::string::npos || key.find("alt") != std::string::npos)
        return findByPrefix("Indie / Alternative");
    if (key.find("rock") != std::string::npos || key.find("grunge") != std::string::npos)
        return findByPrefix("Rock");
    if (key.find("r&b") != std::string::npos || key.find("rnb") != std::string::npos
        || key.find("soul") != std::string::npos)
        return findByPrefix("R&B / Soul");
    if (key.find("country") != std::string::npos || key.find("americana") != std::string::npos)
        return findByPrefix("Country");
    if (key.find("funk") != std::string::npos || key.find("disco") != std::string::npos)
        return findByPrefix("Funk / Disco");
    if (key.find("lo-fi") != std::string::npos || key.find("lofi") != std::string::npos
        || key.find("chill") != std::string::npos)
        return findByPrefix("Lo-Fi / Chill");
    if (key.find("folk") != std::string::npos || key.find("acoustic") != std::string::npos
        || key.find("singer") != std::string::npos)
        return findByPrefix("Folk / Acoustic");
    if (key.find("ambient") != std::string::npos || key.find("drone") != std::string::npos)
        return findByPrefix("Ambient");
    if (key.find("jazz") != std::string::npos || key.find("blues") != std::string::npos)
        return findByPrefix("Jazz");
    if (key.find("cinema") != std::string::npos || key.find("soundtrack") != std::string::npos
        || key.find("score") != std::string::npos || key.find("podcast") != std::string::npos
        || key.find("spoken") != std::string::npos)
        return findByPrefix("Cinematic / Soundtrack");
    if (key.find("classic") != std::string::npos || key.find("orchestr") != std::string::npos)
        return findByPrefix("Classical");

    return std::nullopt;
}

void AlbumSnapshot::sortTracks(SortColumn column, bool ascending)
{
    auto keyLess = [&](const TrackView& a, const TrackView& b) -> bool
    {
        switch (column)
        {
            case SortColumn::order:       return a.trackId < b.trackId;
            case SortColumn::name:        return a.displayName < b.displayName;
            case SortColumn::duration:    return a.active.durationSeconds < b.active.durationSeconds;
            case SortColumn::integrated:  return a.active.integratedLufs < b.active.integratedLufs;
            case SortColumn::truePeak:    return a.active.truePeakDbtp < b.active.truePeakDbtp;
            case SortColumn::lra:         return a.active.lraLu < b.active.lraLu;
            case SortColumn::psr:         return a.active.psrDb < b.active.psrDb;
            case SortColumn::gainOffset:  return a.gainOffsetLu < b.gainOffsetLu;
            case SortColumn::bandSub:     return a.active.bandsDb[0] < b.active.bandsDb[0];
            case SortColumn::bandBass:    return a.active.bandsDb[1] < b.active.bandsDb[1];
            case SortColumn::bandLowMid:  return a.active.bandsDb[2] < b.active.bandsDb[2];
            case SortColumn::bandHighMid: return a.active.bandsDb[3] < b.active.bandsDb[3];
            case SortColumn::bandHigh:    return a.active.bandsDb[4] < b.active.bandsDb[4];
            case SortColumn::genre:
            {
                const std::string ga = normalizeGenreKey(a.genre);
                const std::string gb = normalizeGenreKey(b.genre);
                if (ga.empty() != gb.empty())
                    return !ga.empty();
                return ga < gb;
            }
            case SortColumn::genreDelta:
            {
                if (a.hasGenreComparison != b.hasGenreComparison)
                    return a.hasGenreComparison;
                return a.genreDeltaLu < b.genreDeltaLu;
            }
        }
        return a.trackId < b.trackId;
    };

    std::stable_sort(tracks.begin(), tracks.end(), [&](const TrackView& a, const TrackView& b)
    {
        return ascending ? keyLess(a, b) : keyLess(b, a);
    });
}

AlbumSnapshot loadAlbumSnapshot(store::Store& store,
                                std::int64_t albumId,
                                const std::vector<std::int64_t>& missingTrackIds)
{
    AlbumSnapshot snap;
    const auto alb = store.album(albumId);
    if (!alb.has_value())
        return snap;

    snap.albumId = alb->id;
    snap.name = alb->name;
    snap.folderPath = alb->folderPath;
    snap.abExcludeOff = alb->abExcludeOff;
    snap.stats.hasCustomTarget = alb->hasCustomTarget;
    snap.stats.customTargetLufs = alb->customTargetLufs;
    snap.runs = store.runsForAlbum(albumId);

    const std::unordered_set<std::int64_t> missingSet(missingTrackIds.begin(), missingTrackIds.end());
    const auto dbTracks = store.tracksForAlbum(albumId);

    bool anyLossless = false;
    bool anyLossy = false;

    for (const auto& tr : dbTracks)
    {
        TrackView tv;
        tv.trackId = tr.id;
        tv.stem = tr.stem;
        tv.displayName = tr.displayName;
        tv.excluded = tr.excluded;
        tv.trimInMs = tr.trimInMs;
        tv.trimOutMs = tr.trimOutMs;
        tv.missing = missingSet.find(tr.id) != missingSet.end();

        auto variants = store.variantsForTrack(tr.id);
        std::sort(variants.begin(), variants.end(), [](const store::VariantRow& a, const store::VariantRow& b)
        {
            return formatRank(a.format) < formatRank(b.format);
        });

        std::optional<store::VariantRow> primaryVar;
        std::optional<store::VariantRow> secondaryVar;
        for (const auto& v : variants)
        {
            if (v.codecClass == "lossless") { tv.hasLosslessMember = true; anyLossless = true; }
            if (v.codecClass == "lossy") { tv.hasLossyMember = true; anyLossy = true; }
        }
        if (!variants.empty())
        {
            primaryVar = variants[0];
            tv.primaryPath = primaryVar->path;
            tv.primaryFormat = primaryVar->format;
            if (!tv.missing)
            {
                std::error_code ec;
                const std::u8string u8(reinterpret_cast<const char8_t*>(tv.primaryPath.data()), tv.primaryPath.size());
                if (!fs::exists(fs::path(u8), ec))
                    tv.missing = true;
            }
        }
        if (variants.size() >= 2)
        {
            tv.hasPair = true;
            secondaryVar = variants[1];
            tv.secondaryPath = secondaryVar->path;
            tv.secondaryFormat = secondaryVar->format;
        }

        // Pull latest ok measurement for primary (and secondary if paired)
        const auto hist = store.measurementHistory(tr.id);
        std::optional<store::MeasurementRow> primaryMeas;
        std::optional<store::MeasurementRow> secondaryMeas;
        for (auto it = hist.rbegin(); it != hist.rend(); ++it)
        {
            if (it->status != "ok" || it->trimInMs.has_value() || it->trimOutMs.has_value())
                continue;
            if (!primaryMeas.has_value() && primaryVar.has_value() && it->variantId == primaryVar->id)
                primaryMeas = *it;
            else if (!secondaryMeas.has_value() && secondaryVar.has_value() && it->variantId == secondaryVar->id)
                secondaryMeas = *it;
            if (primaryMeas.has_value() && (!secondaryVar.has_value() || secondaryMeas.has_value()))
                break;
        }
        if (!primaryMeas.has_value())
            primaryMeas = store.latestOkMeasurement(tr.id);

        if (primaryMeas.has_value())
        {
            tv.full = fromMeasurementRow(*primaryMeas, primaryVar);
            tv.series = store.readSeries(primaryMeas->id);
            if (tv.hasTrim())
                recomputeTrackTrimFromSeries(tv);
            else
                tv.active = tv.full;
        }
        if (secondaryMeas.has_value())
        {
            tv.hasSecondaryMetrics = true;
            tv.secondary = fromMeasurementRow(*secondaryMeas, secondaryVar);
        }

        const auto trackAcks = store.acksForTrack(tr.id);
        snap.acks.insert(snap.acks.end(), trackAcks.begin(), trackAcks.end());
        snap.tracks.push_back(std::move(tv));
    }

    snap.hasMixedFormats = anyLossless && anyLossy;

    if (const auto rawRefs = store.settingGet(refSettingKey(albumId)))
        snap.references = deserializeReferences(*rawRefs);

    snap.recompute();
    return snap;
}

void setTrackExcluded(store::Store& store, AlbumSnapshot& snap, std::int64_t trackId, bool excluded)
{
    if (auto tr = store.track(trackId))
    {
        tr->excluded = excluded;
        store.updateTrack(*tr);
    }
    for (auto& t : snap.tracks)
        if (t.trackId == trackId)
            t.excluded = excluded;
    snap.recompute();
}

void setAlbumAbExcludeOff(store::Store& store, AlbumSnapshot& snap, bool abOff)
{
    if (auto alb = store.album(snap.albumId))
    {
        alb->abExcludeOff = abOff;
        store.updateAlbum(*alb);
    }
    snap.abExcludeOff = abOff;
    snap.recompute();
}

TargetValidationResult setAlbumCustomTarget(store::Store& store, AlbumSnapshot& snap, const std::string& input)
{
    const auto val = validateCustomTargetInput(input);
    if (!val.ok)
        return val;
    if (auto alb = store.album(snap.albumId))
    {
        alb->hasCustomTarget = true;
        alb->customTargetLufs = val.parsedValue;
        store.updateAlbum(*alb);
    }
    snap.stats.hasCustomTarget = true;
    snap.stats.customTargetLufs = val.parsedValue;
    snap.recompute();
    return val;
}

void resetAlbumCustomTarget(store::Store& store, AlbumSnapshot& snap)
{
    if (auto alb = store.album(snap.albumId))
    {
        alb->hasCustomTarget = false;
        alb->customTargetLufs = 0.0;
        store.updateAlbum(*alb);
    }
    snap.stats.hasCustomTarget = false;
    snap.stats.customTargetLufs = 0.0;
    snap.recompute();
}

std::string setTrackTrimSeconds(store::Store& store, AlbumSnapshot& snap,
                                std::int64_t trackId, double trimInSec, double trimOutSec)
{
    for (auto& t : snap.tracks)
    {
        if (t.trackId != trackId)
            continue;
        if (trimInSec < 0.0 || trimOutSec < 0.0)
            return "Trim offsets must be non-negative";
        const double dur = t.full.durationSeconds;
        if (dur >= 3.0 && (dur - trimInSec - trimOutSec) < 3.0)
            return "Trim must leave at least 3.0 s of audio (EC-WF-01)";

        const auto oldIn = t.trimInMs;
        const auto oldOut = t.trimOutMs;
        t.trimInMs = trimInSec > 0.0 ? std::optional<std::int64_t>(static_cast<std::int64_t>(std::llround(trimInSec * 1000.0))) : std::nullopt;
        t.trimOutMs = trimOutSec > 0.0 ? std::optional<std::int64_t>(static_cast<std::int64_t>(std::llround(trimOutSec * 1000.0))) : std::nullopt;

        const std::string err = recomputeTrackTrimFromSeries(t);
        if (!err.empty())
        {
            t.trimInMs = oldIn;
            t.trimOutMs = oldOut;
            recomputeTrackTrimFromSeries(t);
            return err;
        }
        if (auto tr = store.track(trackId))
        {
            tr->trimInMs = t.trimInMs;
            tr->trimOutMs = t.trimOutMs;
            store.updateTrack(*tr);
        }
        snap.recompute();
        return {};
    }
    return "Track not found";
}

void applyTrimAcrossAlbum(store::Store& store, AlbumSnapshot& snap, double trimInSec, double trimOutSec)
{
    for (auto& t : snap.tracks)
    {
        const double dur = t.full.durationSeconds;
        double inS = std::max(0.0, trimInSec);
        double outS = std::max(0.0, trimOutSec);
        if (dur >= 3.0 && (dur - inS - outS) < 3.0)
        {
            const double maxSum = std::max(0.0, dur - 3.0);
            inS = std::min(inS, maxSum);
            outS = std::min(outS, std::max(0.0, maxSum - inS));
        }
        t.trimInMs = inS > 0.0 ? std::optional<std::int64_t>(static_cast<std::int64_t>(std::llround(inS * 1000.0))) : std::nullopt;
        t.trimOutMs = outS > 0.0 ? std::optional<std::int64_t>(static_cast<std::int64_t>(std::llround(outS * 1000.0))) : std::nullopt;
        t.trimAbShowingFull = false;
        recomputeTrackTrimFromSeries(t);
        if (auto tr = store.track(t.trackId))
        {
            tr->trimInMs = t.trimInMs;
            tr->trimOutMs = t.trimOutMs;
            store.updateTrack(*tr);
        }
    }
    snap.recompute();
}

void clearTrimAcrossAlbum(store::Store& store, AlbumSnapshot& snap)
{
    for (auto& t : snap.tracks)
    {
        t.trimInMs = std::nullopt;
        t.trimOutMs = std::nullopt;
        t.trimmed = TrackMetrics{};
        t.active = t.full;
        if (auto tr = store.track(t.trackId))
        {
            tr->trimInMs = std::nullopt;
            tr->trimOutMs = std::nullopt;
            store.updateTrack(*tr);
        }
    }
    snap.recompute();
}

std::string addReferenceFromPath(store::Store& store, AlbumSnapshot& snap, const std::string& utf8Path)
{
    std::error_code ec;
    const std::u8string u8(reinterpret_cast<const char8_t*>(utf8Path.data()), utf8Path.size());
    const fs::path p(u8);

    std::vector<std::string> files;
    if (fs::is_directory(p, ec))
    {
        scan::ScanOptions opts;
        opts.recursive = false;
        opts.policy = scan::MixedFolderPolicy::analyzeAll;
        const auto sr = scan::scanFolder(utf8Path, opts);
        for (const auto& a : sr.albums)
            for (const auto& t : a.tracks)
                files.push_back(t.primary.path);
    }
    else
    {
        files.push_back(utf8Path);
    }

    if (files.empty())
        return "No supported audio files found for reference";

    double sumI = 0.0, sumLra = 0.0, sumPsr = 0.0, maxTp = -200.0;
    std::array<double, 5> sumBands = { 0.0, 0.0, 0.0, 0.0, 0.0 };
    std::vector<double> sumSpec(256, 0.0);
    int okCount = 0;

    for (const auto& f : files)
    {
        engine::analysis::AnalysisParams ap;
        ap.filePath = f;
        ap.computeSpectrum = true;
        const auto b = engine::analysis::analyzeTrack(ap);
        if (!b.ok)
            continue;
        ++okCount;
        sumI += b.loudness.integratedLufs;
        sumLra += b.loudness.lraLu;
        sumPsr += b.spectral.psrDb;
        maxTp = std::max(maxTp, b.truePeak.fileDbtp);
        for (int i = 0; i < 5; ++i)
            sumBands[static_cast<std::size_t>(i)] += b.spectral.bands.dbfs[static_cast<std::size_t>(i)];

        const auto ser = scan::bundleToSeriesRow(0, b);
        if (ser.spectrumFrames.size() == 256)
            for (std::size_t i = 0; i < 256; ++i)
                sumSpec[i] += static_cast<double>(ser.spectrumFrames[i]);
    }

    if (okCount == 0)
        return "Reference audio failed to decode (EC-CC-01)";

    std::int64_t nextId = 1;
    for (const auto& r : snap.references)
        nextId = std::max(nextId, r.id + 1);

    ReferenceEntry entry;
    entry.id = nextId;
    const auto leaf = p.filename().u8string();
    entry.name = std::string(reinterpret_cast<const char*>(leaf.data()), leaf.size());
    entry.sourcePath = utf8Path;
    entry.enabled = true;
    entry.integratedLufs = sumI / static_cast<double>(okCount);
    entry.lraLu = sumLra / static_cast<double>(okCount);
    entry.psrDb = sumPsr / static_cast<double>(okCount);
    entry.truePeakDbtp = maxTp;
    for (int i = 0; i < 5; ++i)
        entry.bandsDb[static_cast<std::size_t>(i)] = sumBands[static_cast<std::size_t>(i)] / static_cast<double>(okCount);
    entry.spectrum256.resize(256, 0);
    for (std::size_t i = 0; i < 256; ++i)
        entry.spectrum256[i] = static_cast<std::uint16_t>(std::llround(sumSpec[i] / static_cast<double>(okCount)));

    snap.references.push_back(std::move(entry));
    snap.recompute();
    saveReferences(store, snap);
    return {};
}

void toggleReferenceEnabled(store::Store& store, AlbumSnapshot& snap, std::int64_t refId, bool enabled)
{
    for (auto& r : snap.references)
        if (r.id == refId)
            r.enabled = enabled;
    saveReferences(store, snap);
}

void removeReference(store::Store& store, AlbumSnapshot& snap, std::int64_t refId)
{
    snap.references.erase(
        std::remove_if(snap.references.begin(), snap.references.end(),
                       [refId](const ReferenceEntry& r) { return r.id == refId; }),
        snap.references.end());
    saveReferences(store, snap);
}

std::vector<RunTrackDelta> computeRunDiff(store::Store& store,
                                          std::int64_t albumId,
                                          std::int64_t runA,
                                          std::int64_t runB)
{
    const auto raw = store.measurementDiff(albumId, runA, runB);
    std::vector<RunTrackDelta> out;
    out.reserve(raw.size());
    for (const auto& r : raw)
    {
        RunTrackDelta d;
        d.trackId = r.trackId;
        const auto tr = store.track(r.trackId);
        d.displayName = tr.has_value() ? tr->displayName : r.stem;
        d.hasBefore = r.before.has_value();
        d.hasAfter = r.after.has_value();
        if (d.hasBefore)
            d.beforeLufs = r.before->integratedLufs;
        if (d.hasAfter)
            d.afterLufs = r.after->integratedLufs;
        if (d.hasBefore && d.hasAfter)
        {
            d.deltaLufs = r.after->integratedLufs - r.before->integratedLufs;
            d.deltaTpDb = r.after->truePeakDbtp - r.before->truePeakDbtp;
            d.deltaLraLu = r.after->lraLu.value_or(0.0) - r.before->lraLu.value_or(0.0);
        }
        out.push_back(std::move(d));
    }
    return out;
}

} // namespace mm::albummodel
