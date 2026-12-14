// src/engine/loudness — MM-T04 BS.1770-4 loudness core (PLAN §5 card MM-T04;
// spec AM REQ-AM-05: AC-AM-013 integrated, AC-AM-014 LRA, AC-AM-016 ST series,
// AC-AM-019 determinism, AC-AM-007 mono/stereo channel weights).
//
// Measurement core: vendored libebur128 (ADR-0002; third_party/libebur128,
// MIT) — K-weighting (stage 1 HPF + stage 2 high shelf), 400 ms gating blocks
// with 100 ms steps, absolute (-70 LUFS) + relative (-10 LU) gating for
// integrated, EBU Tech 3341 LRA (3 s ST windows / 100 ms hop, -70 LU absolute
// + -20 LU relative gates), and the short-term series grid (3 s window,
// 100 ms hop — OQ-06). ffmpeg ebur128 wraps this same library, so golden
// parity is algorithmic, not approximated.
//
// Engine purity (WORKER-DIRECTIVES): plain inputs (interleaved float frames +
// params), plain data outputs; no UI/DB/network/wall-clock — the CI purity
// guard (.github/scripts/purity_guard.py) enforces this over src/engine.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mm::engine::loudness
{

//==============================================================================
// Constants pinned by spec (docs/specs/analysis-measurement.md §1).
inline constexpr double kSilenceFloorLufs = -99.9;  // EC-WF-02 display floor:
        // silent / non-measurable loudness reads as this value, never NaN/-inf.
inline constexpr int kStWindowMs = 3000;            // ST window (OQ-06)
inline constexpr int kStHopMs = 100;                // ST hop (OQ-06)

// Short-term series length contract (AC-AM-016): one value per 100 ms hop once
// the trailing 3 s window is fully covered. Matches golden.json's
// "expected_st_len_engine" for every fixture.
inline constexpr std::size_t expectedStLength(double durationSeconds) noexcept
{
    if (!(durationSeconds > 3.0))
        return 1; // short files: one ST value at the end of audio
    return static_cast<std::size_t>((static_cast<long long>(durationSeconds * 1000.0)
                                     - kStWindowMs) / kStHopMs) + 1;
}

//==============================================================================
// Per-file loudness measurement (the subset MM-T04 owns; TP/bands land in
// MM-T05/MM-T06). All values LUFS unless suffixed otherwise.
struct LoudnessResult
{
    bool ok = false;         // false => error set below; fields are then defaults
    int errorCode = 0;       // LoudnessError value
    std::string errorMessage;

    int channels = 0;        // channel config actually measured (1 or 2)

    double integratedLufs = kSilenceFloorLufs;   // AC-AM-013
    double relativeGateLufs = kSilenceFloorLufs; // gated threshold (diagnostic,
                                                 // == golden integrated_threshold)
    double lraLu = kSilenceFloorLufs;            // AC-AM-014
    double maxShortTermLufs = kSilenceFloorLufs; // Max S (feeds PSR in MM-T06)

    // AC-AM-016: ungated ST series, 3 s window / 100 ms hop. Length ==
    // expectedStLength(durationSeconds) for every measured fixture.
    std::vector<double> shortTermSeries;

    // Momentary (400 ms block) series — block j covers [j*hop, j*hop + 400 ms)
    // directly (unshifted, matching libebur128's internal gating blocks 1-to-1).
    // MM-T07 stores this alongside unshiftedStSeries so TRIMMED_FROM_SERIES can
    // re-gate integrated/LRA/Max S (OQ-33) without any decode. Emitted only when
    // collectMomentarySeries() is set on the accumulator; otherwise empty.
    std::vector<double> momentarySeries;

    // Unshifted 3 s ST series: sample i covers [i*hop, i*hop + 3 s) across the
    // full extent (without the 29-sample ffmpeg warm-up prefix shift applied to
    // shortTermSeries). Emitted only when collectMomentarySeries() is set.
    std::vector<double> unshiftedStSeries;
};

enum LoudnessError
{
    loudnessOk = 0,
    unsupportedChannelCount, // v1 scope: >2 channels (R-4 / OQ-23 amendment).
                             // The decoder facade already rejects these with
                             // tooManyChannels; the engine re-checks its own
                             // boundary so it can never silently mis-weight.
    invalidParams,           // sample rate <= 0, null/empty buffer, ...
    measurementFailed,       // libebur128 allocation failure (OOM) — no throws
};

//==============================================================================
// MM-T07 (REQ-AM-09 / OQ-33): result of a re-gate over stored series.
struct RegateResult
{
    bool ok = false;
    int errorCode = 0;       // LoudnessError value
    std::string errorMessage;

    double integratedLufs = kSilenceFloorLufs;   // regateIntegratedFromSeries
    double relativeGateLufs = kSilenceFloorLufs; // surviving-block gate (diag)
    double lraLu = kSilenceFloorLufs;            // rewindowLraFromSeries
    double lraLowLufs = kSilenceFloorLufs;       // P10 anchor (diagnostic)
    double lraHighLufs = kSilenceFloorLufs;      // P95 anchor (diagnostic)
};

//==============================================================================
// Streaming accumulator: feed windowed PCM from the decoder facade chunk by
// chunk (NFR-3 streaming; never materializes a whole file), then finish().
// Deterministic (AC-AM-019): pure function of the frame sequence fed.
class LoudnessAccumulator
{
public:
    // channels must be 1 or 2 (v1 scope). Mono input is passed as one-channel
    // frames; BS.1770-4 mono weighting (L=R, weight 1) is applied internally.
    LoudnessAccumulator(int channels, double sampleRate);
    ~LoudnessAccumulator();

    LoudnessAccumulator(LoudnessAccumulator&&) noexcept;
    LoudnessAccumulator& operator=(LoudnessAccumulator&&) noexcept;
    LoudnessAccumulator(const LoudnessAccumulator&) = delete;
    LoudnessAccumulator& operator=(const LoudnessAccumulator&) = delete;

    // False when the params were rejected (see lastError()).
    bool valid() const noexcept { return state_ != nullptr; }
    int lastErrorCode() const noexcept { return errorCode_; }
    const std::string& lastErrorMessage() const noexcept { return errorMessage_; }

    // Add interleaved frames (frames * channels floats). Safe to call in any
    // chunk sizes — internal block bookkeeping is hop-exact.
    void addFrames(const float* interleaved, std::size_t frames);

    // True when an ST sample was emitted by this call (100 ms grid boundary
    // crossed; the first lands when the 3 s window fills). The value is the
    // last element of `st` if true. Momentary values are not part of the
    // stored contract but stay queryable via momentaryLufs() for probes.
    bool addFramesAndCollect(const float* interleaved, std::size_t frames,
                             std::vector<double>& st,
                             std::vector<double>& momentary);

    bool addFramesAndCollect(const float* interleaved, std::size_t frames,
                             std::vector<double>& st)
    {
        std::vector<double> discard;
        return addFramesAndCollect(interleaved, frames, st, discard);
    }

    // Query mid-stream (after at least one full 3 s window for ST).
    double momentaryLufs() const noexcept;   // last 400 ms block
    double shortTermLufs() const noexcept;   // last 3 s window

    // Frames fed so far. MM-T07 orchestration uses this to clamp each window's
    // feed to the exact ST-grid boundary nextStEndFrames(i) = round(i*hop + 3s)
    // (OQ-27), so a FULL pass stitches windows deterministically at any chunk
    // plan. Purely additive accessor — no behavior change for existing callers.
    std::size_t framesFed() const noexcept;

    // MM-T07: also collect the momentary (400 ms block) series on the ffmpeg
    // event grid into LoudnessResult::momentarySeries at finish(). Default off
    // so existing ST-only paths are untouched.
    void collectMomentarySeries(bool on) noexcept { collectMomentary_ = on; }

    // Close the measurement: integrated (gated), relative gate, LRA, Max S.
    // Applies the -99.9 silence floor to non-measurable values (EC-WF-02).
    LoudnessResult finish(std::vector<double> stSeries) const;

private:
    struct Impl;
    Impl* state_ = nullptr;  // holds ebur128_state*; pimpl keeps libebur128 out
    int channels_ = 0;
    double sampleRate_ = 0.0;
    int errorCode_ = loudnessOk;
    std::string errorMessage_;
    bool collectMomentary_ = false;
};

//==============================================================================
// Convenience one-shot over a fully materialized interleaved buffer (tests,
// small files). Same code path as the streaming accumulator.
LoudnessResult measureBuffer(const float* interleaved, std::size_t frames,
                             int channels, double sampleRate);

//==============================================================================
// MM-T07 / OQ-33: re-gate integrated loudness from stored series with
// BS.1770-4 sub-block semantics — the TRIMMED_FROM_SERIES path (REQ-AM-09).
//
// `momentary` is the stored momentary series on the ffmpeg event grid (same
// indexing as LoudnessResult::momentarySeries): block j covers frames
// [j*hop, j*hop + 400ms) — every 100 ms ST sample therefore participates in
// exactly four gating blocks. Region boundaries are FRAME indices into the
// measured extent (start inclusive, end exclusive; end <= 0 or >= extent = to
// end). Blocks intersecting the region participate; a block whose start lies
// past the region end is not part of the region.
//   * absolute gate: blocks > -70 LUFS survive;
//   * relative gate: ungated mean E_u (linear average over ALL participating
//     blocks, exactly libebur128's arithmetic mean of surviving-block energies);
//     survivors additionally need block energy > E_u * 10^-1.
// integrated = 10*log10(mean gated block energy); no survivor -> -99.9 floor
// (EC-WF-02, never NaN). Floor-valued samples (-99.9) are non-measurable and
// excluded from participation exactly like libebur128's silent blocks.
RegateResult regateIntegratedFromSeries(const std::vector<double>& momentary,
                                        double sampleRate,
                                        std::int64_t regionStartFrame,
                                        std::int64_t regionEndFrame);

//==============================================================================
// MM-T07 / OQ-33: LRA over stored ST samples (EBU Tech 3341): -70 LU absolute
// gate, relative gate at (ungated mean - 7 LU) of the surviving samples, then
// P95 - P10 with ffmpeg/libebur128's exact percentile convention. `stSeries`
// is the stored ungated ST grid; region frame bounds select the participating
// samples (sample i covers frames [i*hop, i*hop + 3s) — a sample participates
// when its window intersects the region).
RegateResult rewindowLraFromSeries(const std::vector<double>& stSeries,
                                   double sampleRate,
                                   std::int64_t regionStartFrame,
                                   std::int64_t regionEndFrame);

} // namespace mm::engine::loudness
