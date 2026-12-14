// src/scan — MM-T10 incremental Refresh service implementation.
#include "mm/scan/RefreshService.h"

#include "detail.h"
#include "mm/engine/AnalyzeTrack.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace mm::scan
{
namespace
{
std::int64_t epochNowMs()
{
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

std::string codecClassString(CodecClass c)
{
    return c == CodecClass::lossless ? "lossless" : "lossy";
}

// Resample linear-frequency STFT meanQuantized (numBins = 4097) onto 256
// log-spaced frequency bins spanning 20 Hz..20 kHz (ADR-0003 / VZ-03).
std::vector<std::uint16_t> resampleLogSpectrum256(const engine::spectral::SpectrumArtifact& art)
{
    constexpr std::size_t kLogBins = 256;
    std::vector<std::uint16_t> out(kLogBins, 0);
    if (art.meanQuantized.empty() || art.sampleRateHz <= 0.0 || art.fftSize <= 0)
        return out;

    const double fMin = 20.0;
    const double fMax = std::min(20000.0, art.sampleRateHz * 0.5);
    if (fMax <= fMin)
        return out;

    const double ratio = fMax / fMin;
    const double binHz = art.sampleRateHz / static_cast<double>(art.fftSize);
    const std::size_t maxBin = art.meanQuantized.size() - 1;

    for (std::size_t i = 0; i < kLogBins; ++i)
    {
        const double t0 = static_cast<double>(i) / static_cast<double>(kLogBins);
        const double t1 = static_cast<double>(i + 1) / static_cast<double>(kLogBins);
        const double f0 = fMin * std::pow(ratio, t0);
        const double f1 = fMin * std::pow(ratio, t1);
        const std::size_t b0 = std::min(maxBin, static_cast<std::size_t>(std::floor(f0 / binHz)));
        const std::size_t b1 = std::min(maxBin, std::max(b0, static_cast<std::size_t>(std::ceil(f1 / binHz))));

        double sum = 0.0;
        std::size_t cnt = 0;
        for (std::size_t b = b0; b <= b1; ++b)
        {
            sum += static_cast<double>(art.meanQuantized[b]);
            ++cnt;
        }
        const double avg = cnt > 0 ? sum / static_cast<double>(cnt) : 0.0;
        out[i] = static_cast<std::uint16_t>(std::clamp<long long>(std::llround(avg), 0, 65535));
    }
    return out;
}

struct VariantJob
{
    std::int64_t trackId = 0;
    std::int64_t variantId = 0;
    std::string trackStem;
    std::string displayName;
    bool isPrimary = false;
    ScanMember member;
    bool reused = false;
    std::int64_t reuseMeasurementId = 0;
    std::string computedHash;
};

struct JobOutput
{
    std::size_t jobIndex = 0;
    engine::analysis::MeasurementBundle bundle;
};

} // namespace

std::string hashFileContentHex(const std::string& utf8Path)
{
    std::ifstream in(utf8ToPath(utf8Path), std::ios::binary);
    if (!in)
        return {};
    // Deterministic 64-bit FNV-1a over raw file bytes.
    std::uint64_t h = 14695981039346656037ULL;
    char buf[65536];
    while (in.read(buf, sizeof(buf)) || in.gcount() > 0)
    {
        const auto n = static_cast<std::size_t>(in.gcount());
        for (std::size_t i = 0; i < n; ++i)
        {
            h ^= static_cast<std::uint8_t>(buf[i]);
            h *= 1099511628211ULL;
        }
    }
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(h));
    return std::string(hex);
}

store::SeriesRow bundleToSeriesRow(std::int64_t measurementId,
                                   const engine::analysis::MeasurementBundle& bundle)
{
    store::SeriesRow s;
    s.measurementId = measurementId;
    s.gridMs = 100;
    s.sampleRate = static_cast<int>(std::llround(bundle.identity.sampleRate));

    s.momentaryDb.reserve(bundle.loudness.momentarySeries.size());
    for (double v : bundle.loudness.momentarySeries)
        s.momentaryDb.push_back(static_cast<float>(v));

    const auto& stSrc = !bundle.loudness.unshiftedStSeries.empty()
                            ? bundle.loudness.unshiftedStSeries
                            : bundle.loudness.stSeries;
    s.shortTermDb.reserve(stSrc.size());
    for (double v : stSrc)
        s.shortTermDb.push_back(static_cast<float>(v));

    // Store per-tile true peak series in msLinear (f32[n] on the 100 ms grid)
    // so both OQ-34 trimmed TP and VZ-01 red clip accents read zero-decode.
    s.msLinear.reserve(bundle.truePeak.tileSeriesDbtp.size());
    for (double v : bundle.truePeak.tileSeriesDbtp)
        s.msLinear.push_back(std::isfinite(v) ? static_cast<float>(v) : -200.0f);

    s.wavePeak = bundle.waveform.wavePeak;
    s.waveRms = bundle.waveform.waveRms;

    if (!bundle.spectral.bandSeriesDbfs.empty())
    {
        const std::size_t steps = bundle.spectral.bandSeriesDbfs.size();
        s.bandFrames.assign(5, std::vector<float>(steps, -200.0f));
        for (std::size_t i = 0; i < steps; ++i)
            for (int b = 0; b < 5; ++b)
                s.bandFrames[static_cast<std::size_t>(b)][i] =
                    static_cast<float>(bundle.spectral.bandSeriesDbfs[i][static_cast<std::size_t>(b)]);
    }

    if (bundle.spectral.hasSpectrum)
        s.spectrumFrames = resampleLogSpectrum256(bundle.spectral.spectrum);

    return s;
}

engine::analysis::MeasurementBundle seriesRowToBundle(const store::MeasurementRow& meas,
                                                      const store::SeriesRow& series)
{
    engine::analysis::MeasurementBundle b;
    b.ok = (meas.status == "ok");
    b.identity.contract = "measurement-bundle-v1";
    b.identity.sampleRate = static_cast<double>(series.sampleRate);
    b.identity.channels = 2;

    const double hop = b.identity.sampleRate / 10.0;
    const std::size_t hops = !series.msLinear.empty()
                                 ? series.msLinear.size()
                                 : (!series.bandFrames.empty() ? series.bandFrames[0].size()
                                                               : series.momentaryDb.size());
    b.measuredFrames = static_cast<std::int64_t>(std::llround(static_cast<double>(hops) * hop));
    b.durationSeconds = b.identity.sampleRate > 0.0
                            ? static_cast<double>(b.measuredFrames) / b.identity.sampleRate
                            : 0.0;

    b.loudness.integratedLufs = meas.integratedLufs;
    b.loudness.lraLu = meas.lraLu.value_or(0.0);
    b.loudness.maxShortTermLufs = meas.stMaxLufs.value_or(engine::loudness::kSilenceFloorLufs);

    b.loudness.momentarySeries.reserve(series.momentaryDb.size());
    for (float v : series.momentaryDb)
        b.loudness.momentarySeries.push_back(static_cast<double>(v));

    b.loudness.unshiftedStSeries.reserve(series.shortTermDb.size());
    for (float v : series.shortTermDb)
        b.loudness.unshiftedStSeries.push_back(static_cast<double>(v));
    b.loudness.stSeries = b.loudness.unshiftedStSeries;

    b.truePeak.fileDbtp = meas.truePeakDbtp;
    b.truePeak.samplePeakDbfs = meas.samplePeakDbfs.value_or(meas.truePeakDbtp);
    b.truePeak.tileSeriesDbtp.reserve(series.msLinear.size());
    for (float v : series.msLinear)
        b.truePeak.tileSeriesDbtp.push_back(v <= -199.5f ? -std::numeric_limits<double>::infinity()
                                                         : static_cast<double>(v));

    b.spectral.bands.dbfs[0] = meas.bandSub.value_or(-200.0);
    b.spectral.bands.dbfs[1] = meas.bandBass.value_or(-200.0);
    b.spectral.bands.dbfs[2] = meas.bandLowmid.value_or(-200.0);
    b.spectral.bands.dbfs[3] = meas.bandHighmid.value_or(-200.0);
    b.spectral.bands.dbfs[4] = meas.bandHigh.value_or(-200.0);
    b.spectral.psrDb = meas.psrDb.value_or(0.0);

    if (series.bandFrames.size() == 5 && !series.bandFrames[0].empty())
    {
        const std::size_t n = series.bandFrames[0].size();
        b.spectral.bandSeriesDbfs.resize(n);
        for (std::size_t i = 0; i < n; ++i)
            for (int band = 0; band < 5; ++band)
                b.spectral.bandSeriesDbfs[i][static_cast<std::size_t>(band)] =
                    static_cast<double>(series.bandFrames[static_cast<std::size_t>(band)][i]);
    }

    b.waveform.wavePeak = series.wavePeak;
    b.waveform.waveRms = series.waveRms;
    b.waveform.bucketCount = series.waveRms.size();
    return b;
}

RefreshResult analyzeOrRefreshAlbum(store::Store& store,
                                    const ScannedAlbum& scanned,
                                    const RefreshOptions& options)
{
    RefreshResult res;
    res.failedFiles = scanned.failedFiles;
    const std::int64_t nowMs = options.nowMs > 0 ? options.nowMs : epochNowMs();

    // 1. Find or create album row.
    std::int64_t albumId = options.existingAlbumId;
    if (albumId <= 0)
    {
        if (auto existing = store.albumByFolder(scanned.folderPath))
        {
            albumId = existing->id;
        }
        else
        {
            store::AlbumRow a;
            a.name = scanned.albumName.empty() ? "Album" : scanned.albumName;
            a.folderPath = scanned.folderPath;
            a.addedAtMs = nowMs;
            albumId = store.insertAlbum(a);
        }
    }
    res.albumId = albumId;
    store.pushRecentAlbum(albumId, 10);

    // 2. Start append-only analysis run.
    const std::string trigger = options.trigger.empty() ? "initial" : options.trigger;
    const std::int64_t runId = store.startRun(albumId, trigger, nowMs);
    res.runId = runId;

    // 3. Index existing tracks by case-folded stem.
    const auto existingTracks = store.tracksForAlbum(albumId);
    std::unordered_map<std::string, store::TrackRow> trackByStem;
    for (const auto& t : existingTracks)
        trackByStem[foldAscii(t.stem)] = t;

    std::unordered_set<std::int64_t> seenTrackIds;
    std::vector<VariantJob> jobs;
    std::vector<std::int64_t> trackOrder;

    // 4. Reconcile scanned tracks & variants, probing cache per variant.
    for (const auto& st : scanned.tracks)
    {
        const std::string stemKey = foldAscii(st.stem);
        std::int64_t trackId = 0;
        store::TrackRow tr;
        auto it = trackByStem.find(stemKey);
        if (it != trackByStem.end())
        {
            tr = it->second;
            trackId = tr.id;
            if (tr.displayName != st.displayName)
            {
                tr.displayName = st.displayName;
                store.updateTrack(tr);
            }
        }
        else
        {
            tr.albumId = albumId;
            tr.stem = stemKey;
            tr.displayName = st.displayName;
            tr.addedAtMs = nowMs;
            trackId = store.insertTrack(tr);
            tr.id = trackId;
            trackByStem[stemKey] = tr;
        }
        seenTrackIds.insert(trackId);
        trackOrder.push_back(trackId);

        // EC-WF-03: check if existing trim bounds exceed newly probed duration.
        const std::int64_t durMs = static_cast<std::int64_t>(std::llround(st.primary.durationSeconds * 1000.0));
        if (durMs > 0 && (tr.trimInMs.has_value() || tr.trimOutMs.has_value()))
        {
            std::int64_t tin = tr.trimInMs.value_or(0);
            std::int64_t tout = tr.trimOutMs.value_or(0);
            const std::int64_t maxSum = std::max<std::int64_t>(0, durMs - 3000);
            if (tin + tout > maxSum || tin < 0 || tout < 0)
            {
                tin = std::clamp<std::int64_t>(tin, 0, maxSum);
                tout = std::clamp<std::int64_t>(tout, 0, maxSum - tin);
                tr.trimInMs = tin > 0 ? std::optional<std::int64_t>(tin) : std::nullopt;
                tr.trimOutMs = tout > 0 ? std::optional<std::int64_t>(tout) : std::nullopt;
                store.updateTrack(tr);
                res.trimAdjustedTrackIds.push_back(trackId);
            }
        }

        // Collect primary + secondary variants for this track.
        std::vector<std::pair<bool, ScanMember>> members;
        members.emplace_back(true, st.primary);
        for (const auto& sec : st.secondary)
            members.emplace_back(false, sec);

        for (const auto& [isPrimary, m] : members)
        {
            const auto probe = store.probeCache(m.path, m.sizeBytes, m.mtimeNs);
            bool hit = false;
            std::int64_t reuseMeasId = 0;
            std::string computedHash;

            if (probe.verdict == store::CacheProbe::Verdict::Hit)
            {
                hit = true;
                reuseMeasId = probe.measurementId;
            }
            else if (probe.verdict == store::CacheProbe::Verdict::NeedsHash)
            {
                computedHash = hashFileContentHex(m.path);
                if (!computedHash.empty())
                {
                    const auto hprobe = store.probeCacheByHash(computedHash);
                    if (hprobe.verdict == store::CacheProbe::Verdict::Hit)
                    {
                        hit = true;
                        reuseMeasId = hprobe.measurementId;
                    }
                }
            }

            store::VariantRow vr;
            vr.trackId = trackId;
            vr.path = m.path;
            vr.format = m.format;
            vr.codecClass = codecClassString(m.codecClass);
            vr.size = m.sizeBytes;
            vr.mtimeNs = m.mtimeNs;
            if (!computedHash.empty())
                vr.contentHash = computedHash;
            vr.durationMs = static_cast<std::int64_t>(std::llround(m.durationSeconds * 1000.0));
            vr.sampleRate = m.sampleRate;
            vr.channels = m.channels;
            const std::int64_t variantId = store.upsertVariant(vr);
            if (!computedHash.empty())
                store.setContentHash(variantId, computedHash);

            VariantJob job;
            job.trackId = trackId;
            job.variantId = variantId;
            job.trackStem = stemKey;
            job.displayName = st.displayName;
            job.isPrimary = isPrimary;
            job.member = m;
            job.reused = hit;
            job.reuseMeasurementId = reuseMeasId;
            job.computedHash = computedHash;
            jobs.push_back(std::move(job));
        }
    }

    // EC-AM-07: tracks that exist in DB for this album but were not present in the scan.
    if (options.trigger != "add_tracks")
    {
        for (const auto& t : existingTracks)
        {
            if (seenTrackIds.find(t.id) == seenTrackIds.end())
                res.missingTrackIds.push_back(t.id);
        }
    }

    const int totalJobs = static_cast<int>(jobs.size());
    std::atomic<int> completedJobs{ 0 };
    std::vector<std::size_t> measureIndices;
    std::map<std::int64_t, std::string> trackOutcome; // one accounting row per track (AC-AM-010)

    auto reportProgress = [&](const std::string& label)
    {
        if (!options.onProgress)
            return;
        RefreshProgress p;
        p.completed = completedJobs.load();
        p.total = totalJobs;
        p.measured = res.measured;
        p.reused = res.reused;
        p.failed = res.failed;
        p.currentTrack = label;
        options.onProgress(p);
    };

    // 5. Fast-path reused variants immediately (byte-identical copy-forward, zero decode).
    for (std::size_t idx = 0; idx < jobs.size(); ++idx)
    {
        const auto& job = jobs[idx];
        if (!job.reused)
        {
            measureIndices.push_back(idx);
            continue;
        }

        const auto prior = store.measurement(job.reuseMeasurementId);
        if (!prior.has_value() || prior->status != "ok")
        {
            measureIndices.push_back(idx);
            continue;
        }

        store::MeasurementRow copy = *prior;
        copy.id = 0;
        copy.trackId = job.trackId;
        copy.variantId = job.variantId;
        copy.runId = runId;
        copy.trimInMs = std::nullopt;
        copy.trimOutMs = std::nullopt;
        const std::int64_t newMeasId = store.insertMeasurement(copy);

        if (auto priorSeries = store.readSeries(job.reuseMeasurementId))
        {
            priorSeries->measurementId = newMeasId;
            store.writeSeries(*priorSeries);
        }

        ++res.reused;
        if (job.isPrimary)
        {
            trackOutcome[job.trackId] = "reused";
            if (options.onTrackReady)
                options.onTrackReady(job.trackId);
        }
        completedJobs.fetch_add(1);
        reportProgress(job.displayName);
    }

    // 6. Parallel measurement of changed/new variants on bounded worker pool.
    bool cancelled = false;
    if (!measureIndices.empty())
    {
        const unsigned hw = std::thread::hardware_concurrency();
        const int defaultWorkers = hw > 1 ? static_cast<int>(hw - 1) : 1;
        const int numWorkers = std::min<int>(
            static_cast<int>(measureIndices.size()),
            options.workerThreads > 0 ? options.workerThreads : defaultWorkers);

        std::atomic<std::size_t> nextIdx{ 0 };
        std::vector<JobOutput> outputs(measureIndices.size());
        std::vector<bool> ran(measureIndices.size(), false);

        auto workerFn = [&]()
        {
            while (true)
            {
                if (options.cancelFlag != nullptr && options.cancelFlag->load())
                    break;
                const std::size_t slot = nextIdx.fetch_add(1);
                if (slot >= measureIndices.size())
                    break;
                const auto& job = jobs[measureIndices[slot]];
                engine::analysis::AnalysisParams ap;
                ap.filePath = job.member.path;
                ap.computeSpectrum = options.computeSpectrum;
                outputs[slot].jobIndex = measureIndices[slot];
                outputs[slot].bundle = engine::analysis::analyzeTrack(ap);
                ran[slot] = true;
            }
        };

        std::vector<std::thread> pool;
        pool.reserve(static_cast<std::size_t>(numWorkers));
        for (int w = 0; w < numWorkers; ++w)
            pool.emplace_back(workerFn);
        for (auto& t : pool)
            t.join();

        if (options.cancelFlag != nullptr && options.cancelFlag->load())
            cancelled = true;

        // 7. Single-writer DB commit of measured results in deterministic order.
        for (std::size_t slot = 0; slot < measureIndices.size(); ++slot)
        {
            if (!ran[slot])
                continue;
            const auto& job = jobs[outputs[slot].jobIndex];
            const auto& b = outputs[slot].bundle;

            store::MeasurementRow mr;
            mr.trackId = job.trackId;
            mr.variantId = job.variantId;
            mr.runId = runId;
            mr.engineVer = kEngineSchemaVersion;

            if (b.ok)
            {
                mr.status = "ok";
                mr.integratedLufs = b.loudness.integratedLufs;
                mr.lraLu = b.loudness.lraLu;
                mr.truePeakDbtp = b.truePeak.fileDbtp;
                mr.samplePeakDbfs = b.truePeak.samplePeakDbfs;
                mr.psrDb = b.spectral.psrDb;
                mr.stMaxLufs = b.loudness.maxShortTermLufs;
                mr.bandSub = b.spectral.bands.dbfs[0];
                mr.bandBass = b.spectral.bands.dbfs[1];
                mr.bandLowmid = b.spectral.bands.dbfs[2];
                mr.bandHighmid = b.spectral.bands.dbfs[3];
                mr.bandHigh = b.spectral.bands.dbfs[4];

                const std::int64_t measId = store.insertMeasurement(mr);
                store.writeSeries(bundleToSeriesRow(measId, b));

                ++res.measured;
                if (job.isPrimary)
                {
                    trackOutcome[job.trackId] = "measured";
                    if (options.onTrackReady)
                        options.onTrackReady(job.trackId);
                }
            }
            else
            {
                mr.status = "failed";
                mr.failReason = b.errorMessage;
                mr.integratedLufs = engine::loudness::kSilenceFloorLufs;
                mr.truePeakDbtp = -99.9;
                store.insertMeasurement(mr);

                ++res.failed;
                if (job.isPrimary)
                    trackOutcome[job.trackId] = "failed";
                res.failedFiles.push_back({ job.member.path, decoder::DecodeErrorCode::readFailed, b.errorMessage });
            }

            completedJobs.fetch_add(1);
            reportProgress(job.displayName);
        }
    }

    // 8. Build per-track accounting outcomes (one per logical track; pairs count once — AC-AM-010).
    std::vector<store::RunOutcome> outcomes;
    if (trigger != "reference")
    {
        for (const auto tid : trackOrder)
        {
            auto it = trackOutcome.find(tid);
            if (it == trackOutcome.end())
                continue;
            const auto tr = store.track(tid);
            const std::string key = tr.has_value() ? tr->stem : std::to_string(tid);
            outcomes.push_back({ key, it->second });
        }
    }

    const std::int64_t finishedMs = options.nowMs > 0 ? options.nowMs : epochNowMs();
    res.status = cancelled ? "aborted" : "done";
    store.finishRun(runId, finishedMs, res.status, res.measured, res.reused, res.failed, outcomes);
    return res;
}

RefreshResult refreshAlbumFromDisk(store::Store& store,
                                   std::int64_t albumId,
                                   const RefreshOptions& options)
{
    RefreshResult res;
    res.albumId = albumId;
    const auto alb = store.album(albumId);
    if (!alb.has_value())
    {
        res.status = "aborted";
        return res;
    }

    ScanOptions sopts;
    sopts.recursive = false;
    sopts.policy = MixedFolderPolicy::analyzeAll;
    const auto scanned = scanFolder(alb->folderPath, sopts);

    ScannedAlbum target;
    target.folderPath = alb->folderPath;
    target.albumName = alb->name;
    if (!scanned.albums.empty())
        target = scanned.albums.front();

    RefreshOptions ropts = options;
    ropts.existingAlbumId = albumId;
    ropts.trigger = "refresh";
    return analyzeOrRefreshAlbum(store, target, ropts);
}

RefreshResult addTracksToAlbum(store::Store& store,
                               std::int64_t albumId,
                               const std::vector<std::string>& utf8Paths,
                               const RefreshOptions& options)
{
    RefreshResult res;
    res.albumId = albumId;
    const auto alb = store.album(albumId);
    if (!alb.has_value())
    {
        res.status = "aborted";
        return res;
    }

    decoder::AudioFormatManager mgr;
    std::vector<ScanMember> newMembers;
    std::vector<ScanFailure> failures;

    for (const auto& p : utf8Paths)
    {
        std::error_code ec;
        const auto fp = utf8ToPath(p);
        if (fs::is_directory(fp, ec))
        {
            ScanOptions sopts;
            sopts.recursive = true;
            sopts.policy = MixedFolderPolicy::analyzeAll;
            const auto sr = scanFolder(p, sopts);
            for (const auto& sa : sr.albums)
            {
                for (const auto& t : sa.tracks)
                {
                    newMembers.push_back(t.primary);
                    for (const auto& s : t.secondary)
                        newMembers.push_back(s);
                }
                failures.insert(failures.end(), sa.failedFiles.begin(), sa.failedFiles.end());
            }
        }
        else if (decoder::AudioFormatManager::isSupportedExtension(p))
        {
            ScanMember m;
            ScanFailure f;
            if (probeFile(mgr, p, m, &f))
                newMembers.push_back(std::move(m));
            else
                failures.push_back(std::move(f));
        }
    }

    // Group new members by folder so pairing runs cleanly per folder (EC-AM-03).
    std::map<std::string, std::vector<ScanMember>> byFolder;
    for (auto& m : newMembers)
    {
        byFolder[pathToUtf8(utf8ToPath(m.path).parent_path())].push_back(std::move(m));
    }

    ScannedAlbum combined;
    combined.folderPath = alb->folderPath;
    combined.albumName = alb->name;
    combined.failedFiles = std::move(failures);

    for (const auto& [folder, members] : byFolder)
    {
        auto paired = pairMembers(members);
        for (auto& t : paired)
            combined.tracks.push_back(std::move(t));
    }

    RefreshOptions ropts = options;
    ropts.existingAlbumId = albumId;
    ropts.trigger = "add_tracks";
    return analyzeOrRefreshAlbum(store, combined, ropts);
}

RefreshResult RefreshCoordinator::runSerialized(store::Store& store,
                                                std::int64_t albumId,
                                                const std::function<RefreshResult()>& fn)
{
    (void)store;
    std::shared_ptr<std::mutex> albumMtx;
    {
        std::lock_guard lk(mapMutex_);
        auto& ptr = albumMutexes_[albumId];
        if (!ptr)
            ptr = std::make_shared<std::mutex>();
        albumMtx = ptr;
        ++activeCounts_[albumId];
    }

    std::lock_guard albumLock(*albumMtx);
    RefreshResult result = fn();

    {
        std::lock_guard lk(mapMutex_);
        auto it = activeCounts_.find(albumId);
        if (it != activeCounts_.end() && --it->second <= 0)
            activeCounts_.erase(it);
    }
    return result;
}

bool RefreshCoordinator::isAlbumActive(std::int64_t albumId) const
{
    std::lock_guard lk(mapMutex_);
    auto it = activeCounts_.find(albumId);
    return it != activeCounts_.end() && it->second > 0;
}

} // namespace mm::scan
