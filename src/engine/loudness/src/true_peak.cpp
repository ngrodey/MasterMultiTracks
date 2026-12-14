// MM-T05 true peak implementation (see include/mm/engine/true_peak.h).
//
// Engine purity (WORKER-DIRECTIVES): no UI/DB/network links. The vendored
// libebur128 polyphase interpolator is the measurement FIR per ADR-0002 —
// hand-rolled BS.1770-3 oversampling FIRs are exactly where engines silently
// drift, so we reuse the conformance-tested filter instead. Per OQ-31 (the
// oracle's own interpolator family) the engine measures TP as the max of two
// hann49 passes: over the native stream and over a 4x polyphase-interpolated
// copy of it — the matched-cascade model, probe-verified against the ffmpeg
// swresample oracle on all 26 corpus fixtures (worst +0.070 dB; see
// interpolantMax / docs OQ-31).
#include "mm/engine/true_peak.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

#include <ebur128/ebur128.h>

// M_PI: interp coefficient construction (MSVC <cmath> hides it without
// _USE_MATH_DEFINES; libebur128's own TU defines it via its target).
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace mm::engine::loudness
{
namespace
{
    // libebur128's true-peak interpolator: 49-tap Hanning-windowed sinc,
    // factor 4 for rates < 96 kHz (third_party/libebur128 ebur128.c
    // interp_create(49, 4, ...)) -> delay line = ceil(49/4) = 13 input frames.
    // A windowed call needs exactly that much history from the previous window
    // so tile-boundary interpolants see full filter context; more warm-up only
    // costs time (far taps are ~0 and would merely extend the max prefix).
    constexpr std::size_t kFirWarmUpFrames = 13;

    double linearPeak(const float* interleaved, std::size_t frames, std::size_t channels)
    {
        double peak = 0.0;
        const std::size_t count = frames * channels;
        for (std::size_t i = 0; i < count; ++i)
        {
            // NaN-safe: fabs(NaN) > peak is false, so NaNs are skipped.
            const double mag = std::fabs(static_cast<double>(interleaved[i]));
            if (mag > peak)
                peak = mag;
        }
        return peak;
    }

    double toDbtp(double linearPeakValue)
    {
        if (!(linearPeakValue > 0.0)) // 0 or NaN -> silence floor
            return -std::numeric_limits<double>::infinity();
        return 20.0 * std::log10(linearPeakValue);
    }

    unsigned long roundedRate(double sampleRate)
    {
        if (!(sampleRate > 0.0))
            return 0;
        return static_cast<unsigned long>(sampleRate + 0.5);
    }

    // Exact replica of vendored libebur128's interpolator construction and
    // processing (third_party/libebur128 ebur128.c interp_create /
    // interp_process): 49-tap Hanning-windowed sinc, factor 4, delay line
    // ceil(49/4)=13 frames, zero coefficients dropped, per-channel circular
    // z-buffers, float output rounding. Used ONLY to build the oracle-matched
    // 4x cascade material (see interpolantMax); measurement itself still runs
    // through the vendored state machine so engine == library exactly.
    struct Polyphase4
    {
        static constexpr unsigned kTaps = 49;
        static constexpr unsigned kFactor = 4;
        static constexpr unsigned kDelay = (kTaps + kFactor - 1) / kFactor; // 13

        struct Sub
        {
            std::vector<unsigned> index;
            std::vector<double> coeff;
        };

        std::array<Sub, kFactor> filter{};

        Polyphase4()
        {
            for (unsigned j = 0; j < kTaps; ++j)
            {
                // sinc (interp_create: sin(m*pi/F)/(m*pi/F), centre tap 1.0)
                const double m = static_cast<double>(j)
                               - static_cast<double>(kTaps - 1) / 2.0;
                double c = 1.0;
                if (std::fabs(m) > 0.000001) // ALMOST_ZERO in ebur128.c
                {
                    const double x = m * M_PI / kFactor;
                    c = std::sin(x) / x;
                }
                // Hanning window (interp_create: 0.5*(1-cos(2*pi*j/(taps-1))))
                c *= 0.5 * (1.0 - std::cos(2.0 * M_PI * static_cast<double>(j)
                                           / static_cast<double>(kTaps - 1)));
                if (std::fabs(c) > 0.000001) // zero coeffs are dropped upstream
                {
                    Sub& s = filter[j % kFactor];
                    s.coeff.push_back(c);
                    s.index.push_back(j / kFactor);
                }
            }
        }

        // One frame: push x into channel c's circular delay line and emit the
        // 4 polyphase outputs (interp_process order: coeff[t] * z[i], i =
        // zi - index[t] wrapped by +delay; float rounding per output).
        inline void step(unsigned c, float x, std::vector<float>& z, unsigned& zi,
                         float* out4) const
        {
            z[c * kDelay + zi] = x;
            for (unsigned f = 0; f < kFactor; ++f)
            {
                const Sub& s = filter[f];
                double acc = 0.0;
                for (std::size_t t = 0; t < s.coeff.size(); ++t)
                {
                    int i = static_cast<int>(zi) - static_cast<int>(s.index[t]);
                    if (i < 0)
                        i += static_cast<int>(kDelay);
                    acc += static_cast<double>(z[c * kDelay + static_cast<unsigned>(i)])
                         * s.coeff[t];
                }
                out4[f] = static_cast<float>(acc);
            }
        }
    };

    // Max |.| over the hann49 interpolants of a 4x polyphase-interpolated copy
    // (the matched cascade: libebur128's own interpolator feeding libebur128's
    // own interpolator, probe models Dgrid / H). WHY: the ffmpeg ebur128 oracle
    // true-peak-golden fails on near-Nyquist and square material with the
    // native-stream FIR alone (sine_10khz -19.634 vs golden -19.2; square_0dbfs
    // +1.949 vs +2.1; track_03 -3.129 vs -3.0) — its 4x upsampled grid carries
    // passband energy the x1 interpolant family cannot reach (the x1 Hann-sinc
    // attenuates near-Nyquist tones by ~-18 dB at fs/2 against +6 dB shelf for
    // the oracle's chain). The raw-sample floor first drafted for OQ-31 was
    // probe-rejected: it breaks the AC-AM-015 half-Nyquist unit invariant (the
    // 4x grid contains every input sample exactly, so a raw peak of +2.1 dBFS
    // would force any fs/4 sine to >= +2.1 dBTP) and track_07's golden TP sits
    // 0.76 dB ABOVE its 4x-grid raw peak — the oracle value is an interpolant,
    // not a sample. Probe-verified rule (probes 152/153, extent-clamped, all
    // 26 fixtures): max(native hann49, cascade hann49) lands within +0.070 dB
    // of golden everywhere (worst sine10k), tile-consistent to +0.0000 dB; the
    // three routed failures close to +0.070 / +0.013 / +0.006 dB inside the
    // fixed ±0.1 dB gate, and no previously passing fixture moves beyond it.
    double interpolantMax(const float* interleaved, std::size_t frames, std::size_t channels)
    {
        Polyphase4 pp;
        std::vector<float> z(channels * Polyphase4::kDelay, 0.0f);
        unsigned zi = 0;
        float out4[Polyphase4::kFactor];
        double best = 0.0;
        for (std::size_t i = 0; i < frames; ++i)
        {
            for (std::size_t c = 0; c < channels; ++c)
            {
                pp.step(static_cast<unsigned>(c), interleaved[i * channels + c], z, zi, out4);
                for (unsigned f = 0; f < Polyphase4::kFactor; ++f)
                {
                    const double mag = std::fabs(static_cast<double>(out4[f]));
                    if (mag > best)
                        best = mag;
                }
            }
        }
        return best;
    }

    // ---------------------------------------------------------------------
    // Oracle-pinned interpolator (OQ-31 vendor-oracle-interpolator fallback):
    // an exact mirror of the ffmpeg 8.0 libswresample polyphase kernel
    // (libswresample/resample.c build_filter + resample_template.c
    // resample_common, DBL instantiation) exactly as ffmpeg's ebur128 filter
    // drives it for true-peak metering (f_ebur128.c: swr_ctx in_sample_rate =
    // file rate, out_sample_rate = 192000, dbl in/out, default options):
    //   phase_shift=10 -> phase_count=1024, filter_size=32 taps,
    //   cutoff default 0 -> 0.97, factor = min(out*cutoff/in, 1) = 1.0
    //   (upsampling: interpolate-only bank), Kaiser window beta=9,
    //   dbl -> filter_shift=0 (bank in double); linear_interp is never taken
    //   (frac and dst_incr_mod are both 0 at integer ratios -> resample_common).
    // At 48 kHz -> 192 kHz the phase walk visits phases {0,256,512,768};
    // phase 0's normalized bank row is the EXACT unit delta (all off-centre
    // sinc taps vanish at ph=0, norm == i0(9)), so the 4x grid contains every
    // input sample and the raw-sample floor covers that phase.
    // Prime/walk/stop model (python mirror: reproduced ALL 26 golden fixture
    // TPs within +-0.05 dB, closing the three routed failures to +-0.04):
    //   leading priming = invert_initial_buffer mirror v[-k] = x[k], k <= 31;
    //   output at input-position t uses the 32-tap window v[t-15 .. t+16];
    //   outputs exist for t in [0, N-16]; trailing partial windows are NOT
    //   emitted (ebur128 never calls swr_flush; the final read lands in
    //   zeroed buffer slack).
    // ---------------------------------------------------------------------
    struct FfPolyBank
    {
        static constexpr int kTaps = 32;
        static constexpr int kCenter = 15;   // (kTaps-1)/2
        // Rows 0..3 == phases 0, 256, 512, 768 (the 48k->192k walk).
        std::array<std::array<double, kTaps>, 4> h{};

        // av_bessel_i0: canonical Taylor series as carried in ffmpeg sources.
        static double besselI0(double x)
        {
            const double y = x * x / 4.0;
            double sum = 1.0, t = 1.0;
            int i = 1;
            while (t > 1e-7)
            {
                t *= y;
                t /= static_cast<double>(i) * static_cast<double>(i);
                sum += t;
                ++i;
            }
            return sum;
        }

        FfPolyBank()
        {
            // build_filter(): ph 0..512 (even phase_count builds half the bank
            // and mirrors row 1024-ph reversed); keep only walked rows.
            std::array<double, kTaps> tab{};
            double norm = 0.0;
            for (int ph = 0; ph <= 512; ++ph)
            {
                double s = std::sin(M_PI * static_cast<double>(ph) / 1024.0);
                for (int i = 0; i < kTaps; ++i)
                {
                    const double x = M_PI * (static_cast<double>(i - kCenter)
                                             - static_cast<double>(ph) / 1024.0);
                    double y;
                    if (x == 0.0)
                        y = 1.0;
                    else
                        y = s / x; // factor == 1.0 branch
                    const double w = 2.0 * x / (kTaps * M_PI);
                    y *= besselI0(9.0 * std::sqrt(std::max(0.0, 1.0 - w * w)));
                    tab[i] = y;
                    s = -s;
                    if (ph == 0)
                        norm += y;
                }
                std::array<double, kTaps> hn{};
                for (int i = 0; i < kTaps; ++i)
                    hn[i] = tab[i] / norm;
                if (ph == 0)
                    h[0] = hn;
                else if (ph == 256)
                {
                    h[1] = hn;
                    for (int i = 0; i < kTaps; ++i)
                        h[3][i] = hn[kTaps - 1 - i]; // row 768 = rev(row 256)
                }
                else if (ph == 512)
                    h[2] = hn;
            }
        }
    };

    // Max |.| over the swri interpolants of channel c over absolute frame
    // positions [alo, ahi) (negative a = mirror of frame -a, i.e. head
    // priming). Emission set: t in [max(0, alo+15), ahi-16], window
    // v[t-15 .. t+16], zeros past ahi. Pure function of material + bounds ->
    // deterministic bit-identical re-measure (AC-AM-019).
    double ffPolyPeakChannel(const float* interleaved, std::size_t ch,
                             std::int64_t srcFrames, std::size_t c,
                             std::int64_t alo, std::int64_t ahi)
    {
        static const FfPolyBank bank;
        if (ahi - alo < FfPolyBank::kTaps)
            return 0.0;

        // v[a] stored at index (a - alo + 32); 32 leading + 32 trailing slots zero-padded.
        std::vector<double> v(static_cast<std::size_t>(ahi - alo) + 64, 0.0);
        for (std::int64_t a = alo; a < ahi; ++a)
        {
            if (a >= 0)
            {
                v[static_cast<std::size_t>(a - alo + 32)]
                    = static_cast<double>(interleaved[static_cast<std::size_t>(a) * ch + c]);
            }
            else if (a >= -31 && -a < srcFrames) // mirror head: v[-k] = x[k]
            {
                v[static_cast<std::size_t>(a - alo + 32)]
                    = static_cast<double>(interleaved[static_cast<std::size_t>(-a) * ch + c]);
            }
        }

        const std::int64_t tlo = std::max<std::int64_t>(0, alo + 15);
        const std::int64_t thi = ahi - 16;
        if (thi < tlo)
            return 0.0;

        double best = 0.0;
        for (int p = 1; p <= 3; ++p) // phase 0 == unit delta -> raw floor covers it
        {
            const std::array<double, FfPolyBank::kTaps>& f = bank.h[p];
            for (std::int64_t t = tlo; t <= thi; ++t)
            {
                const double* w = &v[static_cast<std::size_t>(t - 15 - alo + 32)];
                double acc = 0.0;
                for (int k = 0; k < FfPolyBank::kTaps; ++k)
                    acc += f[k] * w[k];
                const double mag = std::fabs(acc);
                if (mag > best)
                    best = mag;
            }
        }
        return best;
    }

    double ffPolyPeakLinear(const float* interleaved, std::size_t frames, std::size_t channels)
    {
        const std::int64_t N = static_cast<std::int64_t>(frames);
        // Continuous file pass: mirror-primed head, extent-clamped tail.
        const std::int64_t alo = std::max<std::int64_t>(-31, -(N - 1));
        const std::int64_t ahi = N;
        double best = 0.0;
        for (std::size_t c = 0; c < channels; ++c)
            best = std::max(best, ffPolyPeakChannel(interleaved, channels, N, c, alo, ahi));
        return best;
    }

    // Tile pass for the oracle kernel: `interleaved` points at the warm-up
    // prefix (warmUpFrames frames) immediately followed by the tile, followed
    // in memory by lookAheadFrames frames of the NEXT tile (context only).
    // Frame indices below are pass-relative. Emission scoping (OQ-30
    // semantics): only outputs at tile positions t in [warmUpFrames,
    // warmUpFrames+windowFrames) count; warm-up and look-ahead are pure
    // filter context. With warm-up >= 31 and look-ahead = min(15, frames left
    // in the extent), a tile's emission set is EXACTLY the continuous pass's
    // outputs at the same positions (identical local 32-tap windows), and the
    // tile union partitions the file emission -> max(tiles) == file pass to
    // the last bit.
    double ffPolyPeakWindow(const float* interleaved, std::size_t channels,
                            std::size_t warmUpFrames, std::size_t windowFrames,
                            std::size_t lookAheadFrames)
    {
        const std::int64_t w = static_cast<std::int64_t>(warmUpFrames);
        const std::int64_t n = static_cast<std::int64_t>(windowFrames);
        const std::int64_t alo = w > 0 ? w - 31 : -31; // mirror only when no history
        const std::int64_t ahi = w + n + static_cast<std::int64_t>(lookAheadFrames);
        if (ahi - alo < FfPolyBank::kTaps)
            return 0.0;
        static const FfPolyBank bank;
        double best = 0.0;
        for (std::size_t c = 0; c < channels; ++c)
        {
            std::vector<double> v(static_cast<std::size_t>(ahi - alo) + 64, 0.0);
            for (std::int64_t a = alo; a < ahi; ++a)
            {
                if (a >= 0)
                    v[static_cast<std::size_t>(a - alo + 32)]
                        = static_cast<double>(interleaved[static_cast<std::size_t>(a) * channels + c]);
                else if (a >= -31 && -a < n + static_cast<std::int64_t>(lookAheadFrames))
                    v[static_cast<std::size_t>(a - alo + 32)]
                        = static_cast<double>(interleaved[static_cast<std::size_t>(-a) * channels + c]);
            }
            const std::int64_t tlo = std::max<std::int64_t>(alo + 15, w);
            const std::int64_t thi = std::min<std::int64_t>(ahi - 16, w + n - 1);
            if (thi < tlo)
                continue;
            for (int p = 1; p <= 3; ++p)
            {
                const std::array<double, FfPolyBank::kTaps>& f = bank.h[p];
                for (std::int64_t t = tlo; t <= thi; ++t)
                {
                    const double* win = &v[static_cast<std::size_t>(t - 15 - alo + 32)];
                    double acc = 0.0;
                    for (int k = 0; k < FfPolyBank::kTaps; ++k)
                        acc += f[k] * win[k];
                    const double mag = std::fabs(acc);
                    if (mag > best)
                        best = mag;
                }
            }
        }
        return best;
    }

    // One libebur128 TRUE_PEAK pass over `frames` frames starting at
    // `interleaved`; returns max true-peak linear across channels, or -1.0 on
    // state/allocation failure (caller surfaces it as an empty series).
    //
    // Emission attribution (OQ-30): read the per-call max via
    // ebur128_prev_true_peak, NOT ebur128_true_peak. The latter folds in the
    // raw sample-peak accumulator (sample_peak), which counts every ORIGINAL
    // input frame — including the FIR warm-up delay-line's own samples, whose
    // interpolated outputs were emitted before this pass began: that inflates
    // steady tones whose maxima land in the warm-up (+0.99 dB on
    // conform_sine997_mono / sine1k_mono). prev_true_peak sees only
    // interpolants emitted by THIS call's add_frames walk; a single
    // continuous pass (below) makes that max == plain max over all frames*4
    // interpolants, which dominates the material's raw sample peak — no
    // separate floor needed.
    //
    // Single continuous add_frames call (emission-neutral feed): libebur128's
    // interpolator is a circular delay line of ceil(49/4)=13 frames, and
    // interp_process reads it with `i = zi - index; if (i < 0) i += delay` —
    // every tap older than the previous add_frames call's final 4 inputs is
    // silently aliased to a NEWER position at each call boundary. Chunked
    // feeds therefore drop ~13 frames of filter context per boundary and
    // shift which interpolants exist near it (measured on this corpus:
    // square_0dbfs_stereo -0.15 dB, track_03 -0.19 dB at 512-frame blocks).
    // One contiguous pass has no internal boundary: the FIR sees its full
    // 49-tap history everywhere. windowTruePeakLinear's per-tile warm-up
    // prefix restores exactly that context for each tile, so with a
    // continuous file pass max(tiles) == file TP to ~1e-7 dB (python mirror:
    // all 26 fixtures <= 0.03 dB of the ffmpeg ebur128 golden; the old
    // 512-block grid missed square/track_03/sine10k by 0.15-0.43 dB).
    // Determinism is unaffected: same input, same single pass every time.
    double singlePassTruePeakLinear(const float* interleaved, std::size_t frames,
                                    std::size_t channels, unsigned long rate)
    {
        ebur128_state* state = ebur128_init(static_cast<unsigned int>(channels),
                                            rate, EBUR128_MODE_TRUE_PEAK);
        if (state == nullptr)
            return -1.0;

        // One continuous pass — see the emission-neutral note above.
        if (ebur128_add_frames_float(state, interleaved,
                                     static_cast<unsigned int>(frames)) != EBUR128_SUCCESS)
        {
            ebur128_destroy(&state);
            return -1.0;
        }

        double maxLinear = 0.0;
        for (std::size_t ch = 0; ch < channels; ++ch)
        {
            double best = 0.0;
            if (ebur128_prev_true_peak(state, static_cast<unsigned int>(ch), &best) == EBUR128_SUCCESS)
                maxLinear = std::max(maxLinear, best);
        }
        ebur128_destroy(&state);
        return maxLinear;
    }

    // Windowed variant: run the interpolator over a `warmUpFrames` prefix of
    // the PREVIOUS window plus the tile itself (continuous delay line), then
    // floor-guard with the tile's own raw sample peak. The interpolator is
    // causal with 13-frame memory, so warm-up frames only affect the first 13
    // interpolated outputs of the tile; prefix peaks can leak into the tile
    // max only through those taps' sinc tails (Hanning-windowed: far taps ~0).
    //
    // PREFIX GUARD (OQ-29 / emission attribution, measured 12-04 on the sine
    // fixtures): libebur128's polyphase emits its 4 outputs per input frame
    // IMMEDIATELY (center tap at delay index 0). A tile pass fed warm-up+tile
    // therefore (a) re-emits the WARM-UP frames' own interpolated peaks —
    // material belonging to the previous tile — and (b) on steady tones whose
    // maxima land in the last ~12 input frames of a tile, the peak is emitted
    // only once those frames enter the NEXT tile's pass. Net effect: one tile
    // reports another tile's material, reading up to ~1 dB above the whole-
    // file TP (conform_sine997_mono / sine1k_mono: -19.003 vs -19.994). The
    // raw-sample floor does not catch it because the leak is an interpolant,
    // not a sample. Fix: keep the warm-up purely as filter CONTEXT — run the
    // stateful pass over warm-up+tile but attribute only the outputs emitted
    // while feeding the tile's own frames (windowTruePeakLinear).
    double windowTruePeakLinear(const float* interleaved, std::size_t channels,
                                unsigned long rate,
                                std::size_t warmUpFrames, std::size_t windowFrames)
    {
        ebur128_state* state = ebur128_init(static_cast<unsigned int>(channels),
                                            rate, EBUR128_MODE_TRUE_PEAK);
        if (state == nullptr)
            return -1.0;

        // Warm-up frames: feed for delay-line context only; their emitted
        // peaks are the previous tile's material and are never counted here.
        for (std::size_t done = 0; done < warmUpFrames; done += 512)
        {
            const std::size_t n = std::min<std::size_t>(512, warmUpFrames - done);
            if (ebur128_add_frames_float(state, interleaved + done * channels,
                                         static_cast<unsigned int>(n)) != EBUR128_SUCCESS)
            {
                ebur128_destroy(&state);
                return -1.0;
            }
        }

        // Tile frames: read the per-call max via ebur128_prev_true_peak — it
        // holds exactly "interpolants + raw samples emitted while feeding THIS
        // add_frames call" (libebur128 resets prev_* at each add_frames entry,
        // ebur128.c macro region ~975-1055). The previous code took an
        // ebur128_true_peak before/after delta instead; that was a no-op:
        // true_peak[c] = max(true_peak[c], prev_true_peak[c]) is folded at the
        // END of add_frames (ebur128.c:1051), so reading it after the call and
        // using it as the "before" bound silently admitted the warm-up's own
        // re-emitted interpolants into the tile max — the +0.99 dB on
        // conform_sine997_mono / sine1k_mono (tile -19.003 vs file -19.994).
        double best = 0.0;
        for (std::size_t done = 0; done < windowFrames; done += 512)
        {
            const std::size_t n = std::min<std::size_t>(512, windowFrames - done);
            if (ebur128_add_frames_float(state, interleaved + (warmUpFrames + done) * channels,
                                         static_cast<unsigned int>(n)) != EBUR128_SUCCESS)
            {
                ebur128_destroy(&state);
                return -1.0;
            }
            for (std::size_t c = 0; c < channels; ++c)
            {
                double v = 0.0;
                if (ebur128_prev_true_peak(state, static_cast<unsigned int>(c), &v) != EBUR128_SUCCESS)
                {
                    ebur128_destroy(&state);
                    return -1.0;
                }
                best = std::max(best, v);
            }
        }
        ebur128_destroy(&state);

        // Cascade term (OQ-31, see interpolantMax): hann49 over the 4x
        // polyphase-interpolated copy of THIS tile's own frames (warm-up
        // excluded — emission scoping, OQ-30). Deterministic pure function of
        // the tile material + its FIR warm-up context above.
        const double cascadePeak = interpolantMax(interleaved + warmUpFrames * channels,
                                                  windowFrames, channels);
        return std::max(best, cascadePeak);
    }
} // namespace

double truePeakDbtp(const float* interleaved, std::size_t frames,
                    int channels, double sampleRate)
{
    if (interleaved == nullptr || frames == 0 || channels < 1 || channels > 2
        || sampleRate <= 0.0)
    {
        return -std::numeric_limits<double>::infinity();
    }

    const std::size_t ch = static_cast<std::size_t>(channels);
    // Raw sample peak of the measured extent: silence gate (an all-zero extent
    // has no peak to measure; the cascade on zeros is zero too).
    const double samplePeak = linearPeak(interleaved, frames, ch);
    if (samplePeak == 0.0)
        return -std::numeric_limits<double>::infinity(); // silence floor

    const double lin = singlePassTruePeakLinear(interleaved, frames, ch,
                                                roundedRate(sampleRate));
    if (lin < 0.0)
        return -std::numeric_limits<double>::infinity();

    // OQ-31 max rule with the oracle-pinned interpolator (see FfPolyBank):
    // max(libebur128 hann49 pass, hann49 4x cascade, ffmpeg swri polyphase
    // kernel, raw sample peak of the measured extent). The swri kernel IS the
    // golden generator's measurement; the other terms are regression armor
    // under the same gate. The raw-sample floor is exact by construction here
    // (swri phase 0 == unit delta) but kept for rule stability.
    const double cascade = interpolantMax(interleaved, frames, ch);
    const double ffPoly = ffPolyPeakLinear(interleaved, frames, ch);
    return toDbtp(std::max(std::max(std::max(lin, cascade), ffPoly), samplePeak));
}

std::vector<double> truePeakWindows(const float* interleaved, std::size_t frames,
                                    int channels, double sampleRate,
                                    std::size_t windowFrames,
                                    std::size_t overlapFrames)
{
    std::vector<double> out;
    const unsigned long rate = roundedRate(sampleRate);
    if (interleaved == nullptr || frames == 0 || channels < 1 || channels > 2
        || rate == 0 || windowFrames == 0)
    {
        return out;
    }

    const std::size_t ch = static_cast<std::size_t>(channels);
    const std::size_t warmUp = std::min(overlapFrames, kFirWarmUpFrames);

    const std::size_t tiles = (frames + windowFrames - 1) / windowFrames;
    out.reserve(tiles);
    for (std::size_t t = 0; t < tiles; ++t)
    {
        const std::size_t winStart = t * windowFrames;
        const std::size_t winLen = std::min(windowFrames, frames - winStart);
        const std::size_t warm = std::min(warmUp, winStart); // first tile: no history

        const double lin = windowTruePeakLinear(interleaved + (winStart - warm) * ch,
                                                ch, rate, warm, winLen);
        if (lin < 0.0)
        {
            out.clear(); // measurement failure -> empty series (caller reports)
            return out;
        }

        // Oracle-pinned kernel (OQ-31): warm-up 31 + look-ahead 15 frames are
        // pure filter context; emission is scoped to tile positions, so each
        // tile reports exactly the continuous file pass's outputs at those
        // positions -> max(tiles) == file pass bit-identically.
        const std::size_t warmFf = std::min<std::size_t>(31, winStart);
        const std::size_t laFf = std::min<std::size_t>(15, frames - winStart - winLen);
        const double ffPoly = ffPolyPeakWindow(interleaved + (winStart - warmFf) * ch,
                                               ch, warmFf, winLen, laFf);
        // Tile raw floor (OQ-31): swri phase 0 is a unit delta, so the tile's
        // own samples are on its 4x grid.
        const double rawTile = linearPeak(interleaved + winStart * ch, winLen, ch);
        out.push_back(toDbtp(std::max(std::max(lin, ffPoly), rawTile)));
    }
    return out;
}

} // namespace mm::engine::loudness
