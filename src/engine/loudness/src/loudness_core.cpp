// MM-T04 BS.1770-4 loudness core over vendored libebur128 (ADR-0002).
//
// WHY NOT THE STOCK QUERY API DIRECTLY: ffmpeg's ebur128 filter — the QA
// oracle that produced fixtures/expected/golden.json — does not call
// ebur128_loudness_shortterm() at arbitrary points. It feeds libebur128 in
// its internal grid rhythm (first add = 400 ms gating block, then one 100 ms
// step per add) and prints S once per step after the first full 3 s window.
// K-weighted IIR states carry into the averaged 3 s window, so ST values
// depend on WHERE they are read relative to that rhythm: reading at raw
// caller-chunk boundaries diverges from ffmpeg by ~0.7 LU (measured). This
// core replays libebur128's exact internal add sequence — first block 400 ms,
// then 100 ms steps — and reads S after every step boundary once >= 3 s of
// audio has been fed. ST[i] is then bit-comparable to ffmpeg's st_values[i],
// independent of caller chunk sizes (streaming invariance, NFR-3).
//
// LRA: the vendored libebur128 list path prunes short-term blocks under a
// bounded history and diverges from ffmpeg on long material; ffmpeg computes
// LRA through the HISTOGRAM path, so we enable EBUR128_MODE_HISTOGRAM and let
// ebur128_loudness_range() run the same code ffmpeg's filter runs.
#include "mm/engine/Loudness.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <ebur128/ebur128.h>

namespace mm::engine::loudness
{
namespace
{
    bool measurable(double lufs)
    {
        // libebur128 reports non-measurable loudness as -HUGE_VAL.
        return std::isfinite(lufs) && lufs > -1.0e30;
    }

    double applyFloor(double lufs)
    {
        return measurable(lufs) ? lufs : kSilenceFloorLufs; // EC-WF-02
    }
} // namespace

struct LoudnessAccumulator::Impl
{
    ebur128_state* st = nullptr;
    int channels = 0;
    double sampleRate = 0.0;

    std::size_t framesFed = 0;     // per-channel frames consumed by libebur128
    std::size_t stepRemainder = 0; // progress inside the current internal step
    bool firstBlockDone = false;   // first 400 ms gating block emitted?

    // ffmpeg's S-grid: sample i covers [i*hop, i*hop + 3 s) measured from
    // audio start. nextStEndFrames is the framesFed count at which window i
    // (0-based) is complete and its S must be read. Computed with round() on
    // exact frame indices — identical to libebur128's internal block
    // boundaries at hop-multiple rates (48 kHz corpus: 3 s, then every 4800
    // frames), and drift-free at other rates (e.g. 44.1 kHz) where the
    // library's floor-rounded multiples would slip against ffmpeg's grid.
    std::size_t nextStEndFrames = 0;
    std::size_t stIndex = 0;

    std::size_t stEndFor(std::size_t i) const
    {
        const double rate = sampleRate;
        return static_cast<std::size_t>(
            std::llround(static_cast<double>(i) * rate / 10.0 + rate * 3.0));
    }

    // Momentary event grid (MM-T07): ffmpeg prints M at EVERY 100 ms filter
    // boundary like S; event i reflects the 400 ms gating block of blocks
    // ending at (i+1)*hop, and reads land at framesFed == round(i*hop + 400ms)
    // — the same alignment proven for ST (read[j] == ffmpeg event j+29): the
    // internal grid's first read happens after 4 s fed = internal event 30 =
    // ffmpeg M event 29. Events i < 29 have no full block yet -> floor.
    std::size_t nextMEndFrames = 0;
    std::size_t mIndex = 0;
    std::vector<double> momentaryRaw; // raw M reads in internal-block order

    std::size_t mEndFor(std::size_t i) const
    {
        const double rate = sampleRate;
        return static_cast<std::size_t>(
            std::llround(static_cast<double>(i) * rate / 10.0 + rate * 0.4));
    }
};

LoudnessAccumulator::LoudnessAccumulator(int channels, double sampleRate)
{
    if (channels != 1 && channels != 2)
    {
        errorCode_ = unsupportedChannelCount;
        errorMessage_ = "v1 loudness scope is mono/stereo only (R-4); got "
                        + std::to_string(channels) + " channels";
        return;
    }
    if (!(sampleRate > 0.0) || !std::isfinite(sampleRate))
    {
        errorCode_ = invalidParams;
        errorMessage_ = "sample rate must be a positive finite number";
        return;
    }

    // M (momentary probes) | S (ST series grid) | I (integrated gating) |
    // LRA + HISTOGRAM: ffmpeg's ebur128 filter enables the histogram path and
    // ffmpeg is the measurement truth — match it exactly. TRUE_PEAK
    // deliberately NOT requested: MM-T05 owns TP with its own per-window path.
    const int mode = EBUR128_MODE_M | EBUR128_MODE_S | EBUR128_MODE_I
                     | EBUR128_MODE_LRA | EBUR128_MODE_HISTOGRAM;
    state_ = new Impl();
    state_->channels = channels;
    state_->sampleRate = sampleRate;
    state_->st = ebur128_init(static_cast<unsigned int>(channels),
                              static_cast<unsigned long>(sampleRate + 0.5), mode);
    if (state_->st == nullptr)
    {
        errorCode_ = measurementFailed;
        errorMessage_ = "libebur128 init failed";
        delete state_;
        state_ = nullptr;
        return;
    }

    // BS.1770-4 channel weights (AC-AM-007). Set explicitly so mono (one
    // channel -> LEFT, weight 1.0) is unambiguous and a regression cannot
    // silently re-map the default map.
    ebur128_set_channel(state_->st, 0u, EBUR128_LEFT);
    if (channels == 2)
        ebur128_set_channel(state_->st, 1u, EBUR128_RIGHT);

    state_->nextStEndFrames = state_->stEndFor(0); // first full window at 3 s
    state_->nextMEndFrames = state_->mEndFor(0);   // first M read at 400 ms fed
}

LoudnessAccumulator::~LoudnessAccumulator()
{
    if (state_ != nullptr)
    {
        if (state_->st != nullptr)
            ebur128_destroy(&state_->st);
        delete state_;
    }
}

LoudnessAccumulator::LoudnessAccumulator(LoudnessAccumulator&& other) noexcept
    : state_(other.state_), channels_(other.channels_), sampleRate_(other.sampleRate_),
      errorCode_(other.errorCode_), errorMessage_(std::move(other.errorMessage_))
{
    other.state_ = nullptr;
}

LoudnessAccumulator& LoudnessAccumulator::operator=(LoudnessAccumulator&& other) noexcept
{
    if (this != &other)
    {
        this->~LoudnessAccumulator();
        state_ = other.state_;
        channels_ = other.channels_;
        sampleRate_ = other.sampleRate_;
        errorCode_ = other.errorCode_;
        errorMessage_ = std::move(other.errorMessage_);
        other.state_ = nullptr;
    }
    return *this;
}

std::size_t LoudnessAccumulator::framesFed() const noexcept
{
    return state_ == nullptr ? 0 : state_->framesFed;
}

double LoudnessAccumulator::momentaryLufs() const noexcept
{
    if (state_ == nullptr || state_->st == nullptr)
        return kSilenceFloorLufs;
    double out = 0.0;
    if (ebur128_loudness_momentary(state_->st, &out) != EBUR128_SUCCESS)
        return kSilenceFloorLufs;
    return applyFloor(out);
}

double LoudnessAccumulator::shortTermLufs() const noexcept
{
    if (state_ == nullptr || state_->st == nullptr)
        return kSilenceFloorLufs;
    double out = 0.0;
    if (ebur128_loudness_shortterm(state_->st, &out) != EBUR128_SUCCESS)
        return kSilenceFloorLufs;
    return applyFloor(out);
}

bool LoudnessAccumulator::addFramesAndCollect(const float* interleaved,
                                              std::size_t frames,
                                              std::vector<double>& st,
                                              std::vector<double>& momentary)
{
    if (state_ == nullptr || state_->st == nullptr || interleaved == nullptr)
        return false;
    if (frames == 0)
        return false;

    const int ch = state_->channels;
    // libebur128's internal grid at this rate: first gating block = 400 ms,
    // then one block per 100 ms step. Integer arithmetic keeps boundaries on
    // the library's own samples_in_100ms multiples exactly.
    const std::size_t blockFrames = static_cast<std::size_t>(state_->sampleRate) * 4 / 10;
    const std::size_t stepFrames = static_cast<std::size_t>(state_->sampleRate) / 10;

    bool emitted = false;

    // Replay the internal add sequence: adds of at most one internal step, so
    // every gating-block boundary is observed and ST reads land exactly where
    // ffmpeg's filter prints its per-100 ms S metadata. After each add we also
    // flush any ffmpeg-grid window ends covered by framesFed (at 48 kHz these
    // coincide with the internal boundaries; at drift rates they may land
    // mid-add, which is still exact because libebur128's ST window covers all
    // frames fed so far minus its < 100 ms partial tail block).
    std::size_t consumed = 0;
    while (consumed < frames && errorCode_ != measurementFailed)
    {
        const std::size_t need =
            state_->firstBlockDone ? (stepFrames - state_->stepRemainder)
                                   : (blockFrames - state_->stepRemainder);
        const std::size_t take = std::min(need, frames - consumed);

        if (ebur128_add_frames_float(state_->st, interleaved + consumed * ch, take)
            != EBUR128_SUCCESS)
        {
            errorCode_ = measurementFailed;
            errorMessage_ = "libebur128 add_frames failed (allocation)";
            break;
        }
        consumed += take;
        state_->framesFed += take;
        state_->stepRemainder += take;

        if (!state_->firstBlockDone && state_->stepRemainder == blockFrames)
        {
            state_->firstBlockDone = true;
            state_->stepRemainder = 0;
        }
        else if (state_->firstBlockDone && state_->stepRemainder == stepFrames)
        {
            state_->stepRemainder = 0;
        }

        // ffmpeg S-grid flush: window i is complete once framesFed reaches its
        // end frame. The count of complete windows is exactly
        // floor((framesFed - 3*rate)/hopFrames) + 1, so this loop terminates
        // after at most one extra iteration per call in the common case and
        // never reads a window libebur128 has not fully ingested.
        while (state_->framesFed >= state_->nextStEndFrames)
        {
            double out = 0.0;
            st.push_back(ebur128_loudness_shortterm(state_->st, &out) == EBUR128_SUCCESS
                             ? applyFloor(out)
                             : kSilenceFloorLufs);
            emitted = true;
            ++state_->stIndex;
            state_->nextStEndFrames = state_->stEndFor(state_->stIndex);
        }

        // ffmpeg M-grid flush (MM-T07, OQ-33 substrate): the momentary series
        // is stored so TRIMMED_FROM_SERIES can re-gate with BS.1770-4 sub-block
        // semantics without decode. Opt-in: default off keeps existing paths
        // byte-identical. Values are raw momentary() reads at the same
        // internal rhythm as the ST reads (chunk invariant). finish() re-indexes
        // onto the ffmpeg event grid exactly like the ST series below.
        if (collectMomentary_)
        {
            while (state_->framesFed >= state_->nextMEndFrames)
            {
                double out = 0.0;
                state_->momentaryRaw.push_back(
                    ebur128_loudness_momentary(state_->st, &out) == EBUR128_SUCCESS
                        ? applyFloor(out)
                        : kSilenceFloorLufs);
                ++state_->mIndex;
                state_->nextMEndFrames = state_->mEndFor(state_->mIndex);
            }
        }
    }
    return emitted;
}

void LoudnessAccumulator::addFrames(const float* interleaved, std::size_t frames)
{
    std::vector<double> discardSt;
    addFramesAndCollect(interleaved, frames, discardSt, discardSt);
}

LoudnessResult LoudnessAccumulator::finish(std::vector<double> stSeries) const
{
    LoudnessResult r;
    if (state_ == nullptr || state_->st == nullptr)
    {
        r.errorCode = errorCode_ != loudnessOk ? errorCode_ : invalidParams;
        r.errorMessage = errorMessage_.empty() ? "accumulator not valid" : errorMessage_;
        return r;
    }
    if (errorCode_ == measurementFailed)
    {
        r.errorCode = measurementFailed;
        r.errorMessage = errorMessage_;
        return r;
    }

    r.ok = true;
    r.channels = state_->channels;

    double gi = 0.0, gt = 0.0, gl = 0.0;
    ebur128_loudness_global(state_->st, &gi);
    ebur128_relative_threshold(state_->st, &gt);
    ebur128_loudness_range(state_->st, &gl);
    r.integratedLufs = applyFloor(gi);
    r.relativeGateLufs = applyFloor(gt);
    r.lraLu = applyFloor(gl);

    // Short files (< 400 ms): the internal ring never advanced. Emit one
    // floor value so the length contract degenerates cleanly to 1.
    if (stSeries.empty() && state_->framesFed > 0)
    {
        double out = 0.0;
        stSeries.push_back(ebur128_loudness_shortterm(state_->st, &out) == EBUR128_SUCCESS
                               ? applyFloor(out)
                               : kSilenceFloorLufs);
    }

    // Save unshifted full-extent 100 ms ST series before event-alignment
    // truncation so both LRA (ffmpeg 100 ms hop EBU Tech 3342 parity) and
    // TRIMMED_FROM_SERIES (MM-T07) share the exact same ST grid.
    std::vector<double> unshiftedSt = stSeries;

    // Event alignment (AC-AM-016): ffmpeg's ebur128 metadata stream stamps S
    // at EVERY 100 ms filter-frame boundary: event i reflects the 3 s ring of
    // 100 ms-stepped momentary blocks ending at (i+1)*hop, with the ring's
    // unwritten slots zero (events 0..28 are unmeasurable in ffmpeg too —
    // it prints them as its silence marker ~ -120.69). The corpus indexes
    // anchors by ffmpeg's event index (build_golden.py: st_index =
    // round(t_s/0.1) into ffmpeg st_values[]), so OUR series must carry the
    // same index. The internal grid above reads the identical ring at
    // framesFed = j*hop + 3 s, i.e. at ffmpeg event index j + 29 (probe on
    // gated_program_stereo: read[j] == ffmpeg S[j+29] to 4 decimals at the
    // anchor indices; libebur128 step boundaries == ffmpeg M events exactly).
    // Re-index: S[i] = kSilenceFloorLufs for i < 29 (ffmpeg's zero-ring
    // events), old[i-29] beyond. The series covers ffmpeg events
    // 0..expectedLen-1 with expectedLen = floor((framesFed - 3 s)/hop) + 1 —
    // exactly golden's expected_st_len_engine. Deterministic and chunk
    // invariant: every entry is a function of cumulative frames fed only.
    const std::size_t rateInt = static_cast<std::size_t>(state_->sampleRate);
    const std::size_t windowFrames = rateInt * 3;
    const std::size_t hop = rateInt / 10;
    if (!stSeries.empty() && state_->framesFed >= windowFrames && hop > 0)
    {
        const std::size_t expectedLen =
            static_cast<std::size_t>(
                static_cast<double>(state_->framesFed - windowFrames)
                / static_cast<double>(hop)) + 1;
        std::vector<double> aligned;
        aligned.reserve(expectedLen);
        for (std::size_t i = 0; i < expectedLen; ++i)
        {
            if (i < 29)
                aligned.push_back(kSilenceFloorLufs);
            else if (i - 29 < stSeries.size())
                aligned.push_back(stSeries[i - 29]);
            else
                aligned.push_back(stSeries.back()); // unreachable when sizes match
        }
        stSeries = std::move(aligned);
    }

    // Max S over the ungated ST series (spec §1; PSR substrate for MM-T06).
    // Computed on the FINAL (event-aligned) series so AC-AM-017's internal
    // check "Max S == max(ST)" holds against exactly what subscribers see.
    double maxS = -std::numeric_limits<double>::infinity();
    for (const double v : stSeries)
        maxS = std::max(maxS, v);
    r.maxShortTermLufs = measurable(maxS) ? maxS : kSilenceFloorLufs;

    r.shortTermSeries = std::move(stSeries);

    // EBU Tech 3342 LRA over the 100 ms ST grid (matches ffmpeg ebur128's
    // 100 ms step rather than libebur128's 1.0 s step — AC-AM-014).
    if (!unshiftedSt.empty())
    {
        const auto lra100 = rewindowLraFromSeries(unshiftedSt, state_->sampleRate, 0, 0);
        if (lra100.ok)
            r.lraLu = lra100.lraLu;
    }

    // Momentary + unshifted ST series (MM-T07, OQ-33): keep raw unshifted grids
    // where momentarySeries[j] covers [j*hop, j*hop + 400 ms) and
    // unshiftedStSeries[i] covers [i*hop, i*hop + 3 s) across the full extent.
    if (collectMomentary_)
    {
        r.momentarySeries = state_->momentaryRaw;
        r.unshiftedStSeries = std::move(unshiftedSt);
    }
    return r;
}

LoudnessResult measureBuffer(const float* interleaved, std::size_t frames,
                             int channels, double sampleRate)
{
    LoudnessAccumulator acc(channels, sampleRate);
    if (!acc.valid())
        return acc.finish({});
    std::vector<double> st;
    acc.addFramesAndCollect(interleaved, frames, st);
    return acc.finish(std::move(st));
}

//==============================================================================
// MM-T07 (REQ-AM-09 / OQ-33): re-gate from stored series — mirrors libebur128
// arithmetic exactly (ebur128_energy_to_loudness = 10*log10(E) - 0.691;
// integrated uses -70 LUFS abs + -10 LU rel; LRA uses -70 LUFS abs + -20 LU rel
// + P95 - P10) so a full-extent regate of a FULL bundle reproduces the bundle's
// own integrated/LRA values.

namespace
{
    constexpr double kRelativeGateFactorIntegrated = 0.1;  // pow(10, -10/10)
    constexpr double kRelativeGateFactorLra = 0.01;        // pow(10, -20/10)
    constexpr double kAbsGateLufs = -70.0;

    double lufsToEnergy(double lufs) noexcept
    {
        return std::pow(10.0, (lufs + 0.691) / 10.0);
    }

    double energyToLufs(double energy) noexcept
    {
        return 10.0 * std::log10(energy) - 0.691;
    }

    // Region frame bounds -> participating series indices. Sample i covers
    // frames [i*hop, round(i*hop + windowLen)). A sample participates when its
    // window lies inside [startFrame, endFrame), matching a fresh decode of
    // that region without bleeding audio from outside the cut.
    std::pair<std::size_t, std::size_t> containedRange(std::size_t seriesLen, double sampleRate,
                                                       double windowSeconds,
                                                       std::int64_t startFrame,
                                                       std::int64_t endFrame)
    {
        const double hop = sampleRate / 10.0;
        const double winFrames = sampleRate * windowSeconds;
        std::size_t lo = 0;
        while (lo < seriesLen
               && static_cast<std::int64_t>(std::llround(static_cast<double>(lo) * hop)) < startFrame)
        {
            ++lo;
        }
        std::size_t hi = seriesLen;
        if (endFrame > 0)
        {
            while (hi > lo
                   && static_cast<std::int64_t>(
                          std::llround(static_cast<double>(hi - 1) * hop + winFrames))
                          > endFrame)
            {
                --hi;
            }
        }
        return { lo, hi };
    }
} // namespace

RegateResult regateIntegratedFromSeries(const std::vector<double>& momentary,
                                        double sampleRate,
                                        std::int64_t regionStartFrame,
                                        std::int64_t regionEndFrame)
{
    RegateResult r;
    if (momentary.empty() || !std::isfinite(sampleRate) || sampleRate <= 0.0
        || regionStartFrame < 0)
    {
        r.errorCode = invalidParams;
        r.errorMessage = "empty series or invalid params";
        return r;
    }

    const auto [lo, hi] = containedRange(momentary.size(), sampleRate, 0.4,
                                         regionStartFrame, regionEndFrame);

    // Pass 1: absolute gate (-70 LUFS), matching libebur128's gating blocks.
    double gateSum = 0.0;
    std::size_t gateCount = 0;
    for (std::size_t i = lo; i < hi; ++i)
    {
        if (!measurable(momentary[i]) || momentary[i] < kAbsGateLufs)
            continue;
        gateSum += lufsToEnergy(momentary[i]);
        ++gateCount;
    }
    r.ok = true;
    if (gateCount == 0)
        return r; // silent / empty region -> -99.9 floor (EC-WF-02)

    const double meanEnergy = gateSum / static_cast<double>(gateCount);
    const double relThreshold = meanEnergy * kRelativeGateFactorIntegrated;

    // Pass 2: relative gate (ungated mean - 10 LU).
    double sum = 0.0;
    std::size_t count = 0;
    for (std::size_t i = lo; i < hi; ++i)
    {
        if (!measurable(momentary[i]) || momentary[i] < kAbsGateLufs)
            continue;
        const double e = lufsToEnergy(momentary[i]);
        if (e >= relThreshold)
        {
            sum += e;
            ++count;
        }
    }

    if (count == 0)
        return r;
    r.integratedLufs = energyToLufs(sum / static_cast<double>(count));
    r.relativeGateLufs = energyToLufs(relThreshold);
    return r;
}

RegateResult rewindowLraFromSeries(const std::vector<double>& stSeries,
                                   double sampleRate,
                                   std::int64_t regionStartFrame,
                                   std::int64_t regionEndFrame)
{
    RegateResult r;
    if (stSeries.empty() || !std::isfinite(sampleRate) || sampleRate <= 0.0
        || regionStartFrame < 0)
    {
        r.errorCode = invalidParams;
        r.errorMessage = "empty series or invalid params";
        return r;
    }

    const auto [lo, hi] = containedRange(stSeries.size(), sampleRate, 3.0,
                                         regionStartFrame, regionEndFrame);

    // Pass 1 (EBU Tech 3342): -70 LUFS absolute gate.
    std::vector<double> survivorEnergies;
    survivorEnergies.reserve(hi - lo);
    double energySum = 0.0;
    for (std::size_t i = lo; i < hi; ++i)
    {
        if (!measurable(stSeries[i]) || stSeries[i] < kAbsGateLufs)
            continue;
        const double e = lufsToEnergy(stSeries[i]);
        survivorEnergies.push_back(e);
        energySum += e;
    }
    r.ok = true;
    if (survivorEnergies.empty())
    {
        r.lraLu = 0.0;
        return r;
    }

    // Pass 2: relative gate at ungated mean - 20 LU.
    const double relThreshold = (energySum / static_cast<double>(survivorEnergies.size()))
                                * kRelativeGateFactorLra;
    std::vector<double> gated;
    gated.reserve(survivorEnergies.size());
    for (const double e : survivorEnergies)
        if (e >= relThreshold)
            gated.push_back(e);
    if (gated.empty())
    {
        r.lraLu = 0.0;
        return r;
    }

    std::sort(gated.begin(), gated.end());
    const std::size_t lowIdx = static_cast<std::size_t>(
        static_cast<double>(gated.size() - 1) * 0.10 + 0.5);
    const std::size_t highIdx = static_cast<std::size_t>(
        static_cast<double>(gated.size() - 1) * 0.95 + 0.5);
    r.lraLowLufs = energyToLufs(gated[lowIdx]);
    r.lraHighLufs = energyToLufs(gated[highIdx]);
    r.lraLu = std::max(r.lraHighLufs - r.lraLowLufs, 0.0);
    return r;
}

} // namespace mm::engine::loudness
