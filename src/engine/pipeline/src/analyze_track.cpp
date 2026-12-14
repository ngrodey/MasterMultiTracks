// MM-T07 analyze_track() orchestration (REQ-AM-09). See AnalyzeTrack.h.
// Lane: src/engine/pipeline/. No UI, no DB, no wall-clock, no exceptions past
// the boundary — every failure surfaces as bundle.errorCode/errorMessage.
#include "mm/engine/AnalyzeTrack.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "mm/engine/Loudness.h"
#include "mm/engine/Spectral.h"
#include "mm/engine/true_peak.h"

namespace mm::engine::analysis
{

std::string engineBuildId()
{
    // Compile-time only (AC-AM-019 / determinism): engine version + compiler
    // identity. Bump the version when measurement semantics change so a stored
    // bundle always names the code that produced it.
    return "mm-engine/0.1.0 ("
#if defined(_MSC_VER)
           "MSVC"
#elif defined(__clang__)
           "clang"
#elif defined(__GNUC__)
           "gcc"
#else
           "unknown-compiler"
#endif
           ")";
}

namespace
{

constexpr std::int64_t kAllFrames = std::numeric_limits<std::int64_t>::max();

// Interleaved -> planar (measureBands/measureBandSeries/buildSpectrumArtifact take planar channels).
std::vector<std::vector<float>> toPlanar(const std::vector<float>& interleaved,
                                         std::size_t frames, int channels)
{
    std::vector<std::vector<float>> planar(static_cast<std::size_t>(channels));
    for (auto& p : planar)
        p.resize(frames);
    const auto ch = static_cast<std::size_t>(channels);
    for (std::size_t i = 0; i < frames; ++i)
        for (std::size_t c = 0; c < ch; ++c)
            planar[c][i] = interleaved[i * ch + c];
    return planar;
}

double computeSamplePeakDbfs(const std::vector<float>& interleaved) noexcept
{
    double peak = 0.0;
    for (const float v : interleaved)
    {
        const double mag = std::fabs(static_cast<double>(v));
        if (mag > peak)
            peak = mag;
    }
    return peak > 0.0 ? 20.0 * std::log10(peak) : -std::numeric_limits<double>::infinity();
}

void failBundle(MeasurementBundle& b, int code, const std::string& msg)
{
    b.ok = false;
    b.errorCode = code;
    b.errorMessage = msg;
}

// One streaming measurement pass over decoded region [regionStart, regionEnd):
// loudness (with momentary + unshifted ST collection for OQ-33), TP tiles
// (OQ-30/31), 5-band table + 100 ms band series (REQ-AM-09), optional spectrum
// artifact (MM-T06), and PSR (AC-AM-017).
MeasurementBundle measureExtent(decoder::AudioFile& file,
                                std::int64_t regionStart,
                                std::int64_t regionEnd,
                                int channels,
                                double sampleRate,
                                const spectral::BandFilterConfig& bandConfig,
                                bool computeSpectrum)
{
    MeasurementBundle b;
    const std::int64_t regionFrames = regionEnd - regionStart;
    const auto rateInt = static_cast<std::size_t>(std::llround(sampleRate));
    const std::size_t hop = rateInt / 10; // 100 ms grid (OQ-27)

    loudness::LoudnessAccumulator acc(channels, sampleRate);
    if (!acc.valid())
    {
        failBundle(b, measurementFailed, "loudness accumulator: " + acc.lastErrorMessage());
        return b;
    }
    acc.collectMomentarySeries(true); // OQ-33 substrate

    std::vector<double> stRaw;
    stRaw.reserve(static_cast<std::size_t>(regionFrames) / std::max<std::size_t>(hop, 1) + 2);

    // Streaming window plan: ~5 s windows, clamped forward to exact ST-grid
    // boundaries round(i*hop + 3 s) (AC-AM-019 cross-chunking invariance).
    const std::int64_t baseWindow = static_cast<std::int64_t>(rateInt) * 5;
    for (std::int64_t pos = 0; pos < regionFrames;)
    {
        const std::int64_t want = std::min<std::int64_t>(baseWindow, regionFrames - pos);
        std::int64_t target = pos + want;
        if (target < regionFrames && hop > 0)
        {
            const double nextI = static_cast<double>(acc.framesFed()) / static_cast<double>(hop) - 30.0 + 1.0;
            const std::size_t i = nextI > 0.0 ? static_cast<std::size_t>(std::ceil(nextI)) : 0;
            const std::int64_t gridEnd = static_cast<std::int64_t>(
                std::llround(static_cast<double>(i) * hop + rateInt * 3.0));
            target = std::max(target, std::min<std::int64_t>(gridEnd, regionFrames));
        }

        decoder::DecodeError derr;
        const decoder::PcmWindow w = file.readWindow(regionStart + pos, target - pos, &derr);
        if (derr)
        {
            failBundle(b, decodeFailed,
                       "readWindow(" + std::to_string(regionStart + pos) + "): " + derr.message);
            return b;
        }
        if (w.frames != target - pos)
        {
            failBundle(b, measurementFailed,
                       "window short: got " + std::to_string(w.frames)
                           + " want " + std::to_string(target - pos));
            return b;
        }
        acc.addFramesAndCollect(w.samples.data(), static_cast<std::size_t>(w.frames), stRaw);
        pos = target;
    }

    loudness::LoudnessResult lr = acc.finish(std::move(stRaw));
    if (!lr.ok)
    {
        failBundle(b, measurementFailed, "loudness finish: " + lr.errorMessage);
        return b;
    }

    // Whole-region read for true-peak tiles, zero-phase 5-band filters, and STFT.
    decoder::DecodeError derr;
    const decoder::PcmWindow whole = file.readWindow(regionStart, regionFrames, &derr);
    if (derr || whole.frames != regionFrames)
    {
        failBundle(b, decodeFailed, "region reread failed: " + derr.message);
        return b;
    }

    const double samplePeak = computeSamplePeakDbfs(whole.samples);
    const double fileTp = loudness::truePeakDbtp(whole.samples.data(),
                                                 static_cast<std::size_t>(regionFrames),
                                                 channels, sampleRate);
    const auto tiles = loudness::truePeakWindows(whole.samples.data(),
                                                 static_cast<std::size_t>(regionFrames),
                                                 channels, sampleRate, hop);

    // Bands: whole-region table + 100 ms per-hop band series (REQ-AM-09).
    const auto planar = toPlanar(whole.samples, static_cast<std::size_t>(regionFrames), channels);
    std::vector<const float*> chans(static_cast<std::size_t>(channels));
    for (int c = 0; c < channels; ++c)
        chans[static_cast<std::size_t>(c)] = planar[static_cast<std::size_t>(c)].data();

    const auto bands = spectral::measureBands(chans.data(), channels,
                                              static_cast<std::size_t>(regionFrames),
                                              sampleRate, bandConfig);
    auto bandSeries = spectral::measureBandSeries(chans.data(), channels,
                                                  static_cast<std::size_t>(regionFrames),
                                                  sampleRate, bandConfig);

    b.ok = true;
    b.measuredFrames = regionFrames;
    b.durationSeconds = static_cast<double>(regionFrames) / sampleRate;
    b.loudness.integratedLufs = lr.integratedLufs;
    b.loudness.relativeGateLufs = lr.relativeGateLufs;
    b.loudness.lraLu = lr.lraLu;
    b.loudness.maxShortTermLufs = lr.maxShortTermLufs;
    b.loudness.stSeries = std::move(lr.shortTermSeries);
    b.loudness.momentarySeries = std::move(lr.momentarySeries);
    b.loudness.unshiftedStSeries = std::move(lr.unshiftedStSeries);
    b.truePeak.fileDbtp = fileTp;
    b.truePeak.samplePeakDbfs = samplePeak;
    b.truePeak.tileSeriesDbtp = tiles;
    b.spectral.bands = bands;
    b.spectral.bandSeriesDbfs = std::move(bandSeries);
    b.spectral.psrDb = spectral::computePsr(fileTp, lr.maxShortTermLufs);
    b.waveform = waveform::buildWaveformBuckets(
        whole.samples.data(), static_cast<std::size_t>(regionFrames), channels);

    if (computeSpectrum && regionFrames > 0)
    {
        b.spectral.spectrum = spectral::buildSpectrumArtifact(
            chans.data(), channels, static_cast<std::size_t>(regionFrames), sampleRate);
        b.spectral.hasSpectrum = true;
    }
    return b;
}

void appendEscapedJsonString(std::string& out, const std::string& s)
{
    out.push_back('"');
    for (const char c : s)
    {
        switch (c)
        {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20)
                {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += buf;
                }
                else
                {
                    out.push_back(c);
                }
                break;
        }
    }
    out.push_back('"');
}

void appendJsonDouble(std::string& out, double v)
{
    if (!std::isfinite(v))
    {
        out += "null";
        return;
    }
    char buf[64];
    auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), v, std::chars_format::general, 9);
    if (ec == std::errc())
        out.append(buf, ptr);
    else
        out += "null";
}

void appendJsonDoubleArray(std::string& out, const std::vector<double>& arr)
{
    out.push_back('[');
    for (std::size_t i = 0; i < arr.size(); ++i)
    {
        if (i > 0)
            out.push_back(',');
        appendJsonDouble(out, arr[i]);
    }
    out.push_back(']');
}

} // namespace

MeasurementBundle analyzeTrack(const AnalysisParams& params)
{
    MeasurementBundle b;
    b.identity.contract = "measurement-bundle-v1";
    b.identity.engineBuild = engineBuildId();
    b.regionStartFrame = params.regionStartFrame;
    b.regionEndFrame = params.regionEndFrame;
    b.sourceMeasurementId = params.sourceMeasurementId;

    if (params.regionStartFrame < 0)
    {
        failBundle(b, invalidParams, "regionStartFrame must be >= 0");
        return b;
    }

    if (params.mode == BundleMode::trimmedFromSeries)
    {
        failBundle(b, invalidParams,
                   "TRIMMED_FROM_SERIES requires analyzeTrimmedFromSeries(source bundle, region)");
        return b;
    }

    decoder::AudioFormatManager manager;
    decoder::AudioFile file;
    decoder::DecodeError openErr;
    if (!manager.open(params.filePath, file, &openErr))
    {
        failBundle(b, decodeFailed,
                   "open(" + params.filePath + "): code="
                       + std::to_string(static_cast<int>(openErr.code)) + " " + openErr.message);
        return b;
    }

    b.metadata = file.info();
    b.identity.sampleRate = file.info().sampleRate;
    b.identity.channels = file.info().channels;

    if (params.oracleExtentFrames > 0)
        file.setOracleExtent(params.oracleExtentFrames);

    std::int64_t declared = file.info().numSamples;
    if (params.oracleExtentFrames > 0)
        declared = std::min(declared, params.oracleExtentFrames);
    if (declared <= 0)
    {
        failBundle(b, decodeFailed, "decoded extent is empty");
        return b;
    }

    const std::int64_t start = params.regionStartFrame;
    const std::int64_t end = params.regionEndFrame > 0 ? std::min(params.regionEndFrame, declared) : declared;
    if (start >= declared || start >= end)
    {
        failBundle(b, invalidParams,
                   "region [" + std::to_string(start) + ", " + std::to_string(end)
                       + ") outside extent " + std::to_string(declared));
        return b;
    }

    // EC-WF-01: explicit sub-region trims must leave >= 3 s of audio.
    const bool isSubRegion = (start > 0 || end < declared);
    const std::int64_t minRegionFrames = static_cast<std::int64_t>(std::llround(file.info().sampleRate * 3.0));
    if (isSubRegion && declared >= minRegionFrames && (end - start) < minRegionFrames)
    {
        failBundle(b, invalidRegion, "trim region leaves less than 3.0 s of audio (EC-WF-01)");
        return b;
    }

    MeasurementBundle measured = measureExtent(file, start, end, file.info().channels,
                                               file.info().sampleRate, params.bandConfig,
                                               params.computeSpectrum);
    if (!measured.ok)
        return measured;

    measured.identity = b.identity;
    measured.metadata = b.metadata;
    measured.regionStartFrame = start;
    measured.regionEndFrame = end;
    measured.sourceMeasurementId = b.sourceMeasurementId;
    return measured;
}

MeasurementBundle analyzeTrimmedFromSeries(const MeasurementBundle& full,
                                           std::int64_t regionStartFrame,
                                           std::int64_t regionEndFrame,
                                           const std::string& sourceMeasurementId)
{
    MeasurementBundle b;
    b.identity.contract = "measurement-bundle-v1";
    b.identity.engineBuild = engineBuildId();
    b.sourceMeasurementId = sourceMeasurementId;
    b.regionStartFrame = regionStartFrame;

    if (!full.ok)
    {
        failBundle(b, invalidParams, "source bundle is not a valid FULL measurement");
        return b;
    }
    const double sampleRate = full.identity.sampleRate;
    const std::int64_t extent = full.measuredFrames;
    if (extent <= 0 || sampleRate <= 0.0)
    {
        failBundle(b, invalidParams, "source bundle has no measured extent");
        return b;
    }
    if (regionStartFrame < 0 || regionStartFrame >= extent)
    {
        failBundle(b, invalidParams, "region start outside source extent");
        return b;
    }
    const std::int64_t end = regionEndFrame > 0 ? std::min(regionEndFrame, extent) : extent;
    if (end <= regionStartFrame)
    {
        failBundle(b, invalidParams, "region end must be after start");
        return b;
    }

    // EC-WF-01: trim region must leave >= 3 s of audio when trimming a >= 3 s track.
    const std::int64_t minRegionFrames = static_cast<std::int64_t>(std::llround(sampleRate * 3.0));
    if (extent >= minRegionFrames && (end - regionStartFrame) < minRegionFrames)
    {
        failBundle(b, invalidRegion, "trim region leaves less than 3.0 s of audio (EC-WF-01)");
        return b;
    }

    b.regionEndFrame = end;
    const auto rateInt = static_cast<std::size_t>(std::llround(sampleRate));
    const std::size_t hop = rateInt / 10;

    // --- integrated (OQ-33) + LRA from stored series -----------------------
    const auto regate = loudness::regateIntegratedFromSeries(
        full.loudness.momentarySeries, sampleRate, regionStartFrame, end);
    if (!regate.ok)
    {
        failBundle(b, measurementFailed, "integrated re-gate: " + regate.errorMessage);
        return b;
    }

    const auto& stSource = !full.loudness.unshiftedStSeries.empty()
                               ? full.loudness.unshiftedStSeries
                               : full.loudness.stSeries;
    const auto lra = loudness::rewindowLraFromSeries(
        stSource, sampleRate, regionStartFrame, end);
    if (!lra.ok)
    {
        failBundle(b, measurementFailed, "LRA re-window: " + lra.errorMessage);
        return b;
    }

    // Contained 3 s ST windows: sample i covers [i*hop, i*hop + 3 s).
    double maxS = -std::numeric_limits<double>::infinity();
    std::vector<double> regionUnshiftedSt;
    const std::int64_t stWinFrames = static_cast<std::int64_t>(std::llround(sampleRate * 3.0));
    for (std::size_t i = 0; i < stSource.size(); ++i)
    {
        const std::int64_t winStart = static_cast<std::int64_t>(static_cast<double>(i) * hop);
        const std::int64_t winEnd = winStart + stWinFrames;
        if (winStart >= regionStartFrame && winEnd <= end)
        {
            regionUnshiftedSt.push_back(stSource[i]);
            maxS = std::max(maxS, stSource[i]);
        }
    }

    // --- true peak: max over 100 ms tiles intersecting [start, end) (OQ-34) -
    double tp = -std::numeric_limits<double>::infinity();
    for (std::size_t t = 0; t < full.truePeak.tileSeriesDbtp.size(); ++t)
    {
        const std::int64_t tileStart = static_cast<std::int64_t>(t) * static_cast<std::int64_t>(hop);
        const std::int64_t tileEnd = tileStart + static_cast<std::int64_t>(hop);
        if (tileEnd > regionStartFrame && tileStart < end)
        {
            tp = std::max(tp, full.truePeak.tileSeriesDbtp[t]);
            b.truePeak.tileSeriesDbtp.push_back(full.truePeak.tileSeriesDbtp[t]);
        }
    }

    // --- bands: exact energy mean over 100 ms hops inside [start, end) ------
    spectral::BandLevels bands;
    bands.dbfs.fill(-200.0);
    std::array<double, spectral::Band::count> bandEnergySum{};
    std::array<std::size_t, spectral::Band::count> bandHopCount{};
    for (std::size_t s = 0; s < full.spectral.bandSeriesDbfs.size(); ++s)
    {
        const std::int64_t hopStart = static_cast<std::int64_t>(s) * static_cast<std::int64_t>(hop);
        const std::int64_t hopEnd = hopStart + static_cast<std::int64_t>(hop);
        if (hopEnd <= regionStartFrame || hopStart >= end)
            continue;
        b.spectral.bandSeriesDbfs.push_back(full.spectral.bandSeriesDbfs[s]);
        for (int band = 0; band < spectral::Band::count; ++band)
        {
            const double db = full.spectral.bandSeriesDbfs[s][static_cast<std::size_t>(band)];
            if (db > -200.0)
                bandEnergySum[static_cast<std::size_t>(band)] += std::pow(10.0, db / 10.0);
            ++bandHopCount[static_cast<std::size_t>(band)];
        }
    }
    for (int band = 0; band < spectral::Band::count; ++band)
    {
        const auto idx = static_cast<std::size_t>(band);
        if (bandHopCount[idx] > 0 && bandEnergySum[idx] > 0.0)
            bands.dbfs[idx] = 10.0 * std::log10(bandEnergySum[idx] / static_cast<double>(bandHopCount[idx]));
    }

    b.ok = true;
    b.measuredFrames = end - regionStartFrame;
    b.durationSeconds = static_cast<double>(end - regionStartFrame) / sampleRate;
    b.identity.sampleRate = full.identity.sampleRate;
    b.identity.channels = full.identity.channels;
    b.metadata = full.metadata;

    b.loudness.integratedLufs = regate.integratedLufs;
    b.loudness.relativeGateLufs = regate.relativeGateLufs;
    b.loudness.lraLu = lra.lraLu;
    b.loudness.maxShortTermLufs = std::isfinite(maxS) ? maxS : loudness::kSilenceFloorLufs;
    b.loudness.unshiftedStSeries = std::move(regionUnshiftedSt);
    b.loudness.stSeries = b.loudness.unshiftedStSeries;
    b.truePeak.fileDbtp = std::isfinite(tp) ? tp : -std::numeric_limits<double>::infinity();
    b.spectral.bands = bands;
    b.spectral.psrDb = spectral::computePsr(b.truePeak.fileDbtp, b.loudness.maxShortTermLufs);
    b.waveform = waveform::sliceWaveformBuckets(full.waveform, extent, regionStartFrame, end);
    return b;
}

std::string serializeBundleJson(const MeasurementBundle& bundle)
{
    std::string out;
    out.reserve(4096);
    out += "{\"contract\":";
    appendEscapedJsonString(out, bundle.identity.contract);
    out += ",\"engine_build\":";
    appendEscapedJsonString(out, bundle.identity.engineBuild);
    out += ",\"status\":";
    appendEscapedJsonString(out, bundle.ok ? "ok" : "failed");
    if (!bundle.ok)
    {
        out += ",\"error_code\":" + std::to_string(bundle.errorCode);
        out += ",\"error_message\":";
        appendEscapedJsonString(out, bundle.errorMessage);
    }
    out += ",\"sample_rate\":";
    appendJsonDouble(out, bundle.identity.sampleRate);
    out += ",\"channels\":" + std::to_string(bundle.identity.channels);
    out += ",\"measured_frames\":" + std::to_string(bundle.measuredFrames);
    out += ",\"duration_s\":";
    appendJsonDouble(out, bundle.durationSeconds);
    out += ",\"region_start_frame\":" + std::to_string(bundle.regionStartFrame);
    out += ",\"region_end_frame\":" + std::to_string(bundle.regionEndFrame);
    out += ",\"source_measurement_id\":";
    appendEscapedJsonString(out, bundle.sourceMeasurementId);
    out += ",\"loudness\":{\"integrated_lufs\":";
    appendJsonDouble(out, bundle.loudness.integratedLufs);
    out += ",\"relative_gate_lufs\":";
    appendJsonDouble(out, bundle.loudness.relativeGateLufs);
    out += ",\"lra_lu\":";
    appendJsonDouble(out, bundle.loudness.lraLu);
    out += ",\"max_short_term_lufs\":";
    appendJsonDouble(out, bundle.loudness.maxShortTermLufs);
    out += ",\"st_series\":";
    appendJsonDoubleArray(out, bundle.loudness.stSeries);
    out += "},\"true_peak\":{\"file_dbtp\":";
    appendJsonDouble(out, bundle.truePeak.fileDbtp);
    out += ",\"sample_peak_dbfs\":";
    appendJsonDouble(out, bundle.truePeak.samplePeakDbfs);
    out += ",\"tile_series_dbtp\":";
    appendJsonDoubleArray(out, bundle.truePeak.tileSeriesDbtp);
    out += "},\"spectral\":{\"bands_dbfs\":{\"sub\":";
    appendJsonDouble(out, bundle.spectral.bands.dbfs[spectral::Band::sub]);
    out += ",\"bass\":";
    appendJsonDouble(out, bundle.spectral.bands.dbfs[spectral::Band::bass]);
    out += ",\"low_mid\":";
    appendJsonDouble(out, bundle.spectral.bands.dbfs[spectral::Band::lowMid]);
    out += ",\"high_mid\":";
    appendJsonDouble(out, bundle.spectral.bands.dbfs[spectral::Band::highMid]);
    out += ",\"high\":";
    appendJsonDouble(out, bundle.spectral.bands.dbfs[spectral::Band::high]);
    out += "},\"psr_db\":";
    appendJsonDouble(out, bundle.spectral.psrDb);
    out += "}}";
    return out;
}

} // namespace mm::engine::analysis
