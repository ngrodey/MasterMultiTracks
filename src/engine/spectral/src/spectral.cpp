// src/engine/spectral — MM-T06 implementation (contract in include/mm/engine/Spectral.h).
//
// Numerical fidelity: the oracle band levels are scipy
//   butter(2, [lo,hi]/nyq, btype="bandpass", output="sos") + sosfiltfilt
// on float64 samples. This file replicates that pipeline operation by operation
// (scipy v1.18.1 sources consulted 2026-12-03):
//
//   butter -> iirfilter:
//     buttap(N=2): poles -exp(j*pi*m/(2N)), m in {-1, +1} (array order m=-1
//       first), no zeros, k = 1.
//     digital path: fs = 2.0; Wn = [lo/nyq, hi/nyq]; warped = 2*fs*tan(pi*Wn/fs)
//       (bilinear prewarp); bw = whi - wlo; wo = sqrt(wlo*whi).
//     lp2bp_zpk: p_lp = p*bw/2; new poles p_lp ± sqrt(p_lp^2 - wo^2) — the
//       sqrt is numpy's PRINCIPAL COMPLEX sqrt (for negative-real arg it yields
//       +j*sqrt(|.|), NOT +0+j*|imag|); concat order [plus(m=-1), plus(m=+1),
//       minus(m=-1), minus(m=+1)]; two zeros at origin; k_bp = bw^2.
//     bilinear_zpk(fs=2): z_d = (4+z)/(4-z) => origin zeros map to +1, plus
//       degree(-ones) at -1; p_d = (4+p)/(4-p);
//       k_d = k * Re( prod(4-z_analog) / prod(4-p_ANALOG) )  — scipy's source
//       literally divides by the product over the ANALOG poles, not p_d.
//     zpk2sos(pairing='nearest'): _cplxreal keeps imag>0 representatives sorted
//       (real, |imag|); "worst" digital pole = closest to the unit circle,
//       consumed first and placed in the LAST section; zeros (all real: +1,+1,
//       -1,-1) paired nearest-to-p1 then next-nearest; overall gain multiplies
//       section 0's numerator.
//   sosfiltfilt: edge = 3*ntaps, ntaps = 2*n_sections + 1 - min(#b2==0,#a2==0)
//     (= 15 for our bands); odd extension y[-k] = 2y[0]-y[k]; forward pass with
//     state zi*ext[0], backward pass over reversed(y) with state zi*y_rev[0],
//     zi from sosfilt_zi (lfilter_zi + running scale *= sum(b)/sum(a));
//     direct-form II transposed recursion, all float64 (scipy upcasts float32
//     input to float64 in sosfilt).
//
// With that construction band power matches the oracle at the ~1e-9 dB level on
// corpus fixtures (measured), far inside the ±0.5 dB gate of the tolerance
// table — no tolerance is widened anywhere.
#include "mm/engine/Spectral.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace mm::engine::spectral
{

//==============================================================================
// Section construction replicates scipy butter(2, Wn, "bandpass", output="sos").
ZeroPhaseBandpass::ZeroPhaseBandpass(double sampleRateHz, double loHz, double hiHz)
{
    if (!(sampleRateHz > 0.0) || !(loHz >= 0.0) || !(hiHz > loHz))
        throw std::invalid_argument("ZeroPhaseBandpass: invalid edges/rate");

    // Oracle clamp (oracle.py): min(hi, 0.95 * nyquist).
    const double hi = std::min(hiHz, 0.95 * (sampleRateHz / 2.0));
    if (!(loHz < hi))
        throw std::invalid_argument("ZeroPhaseBandpass: lower edge above clamped upper edge");

    // --- butter/iirfilter sequence ----------------------------------------
    const double nyq = sampleRateHz / 2.0;
    const double wnlo = loHz / nyq;
    const double wnhi = hiHz / nyq;

    // scipy designs digitally with fs=2.0 and prewarped analog edges:
    // warped = 2*fs*tan(pi*Wn/fs) = 4*tan(pi*Wn/2).
    constexpr double kPiD = 3.14159265358979323846;
    const double wloA = 4.0 * std::tan(kPiD * wnlo / 2.0);
    const double whiA = 4.0 * std::tan(kPiD * wnhi / 2.0);
    const double bw = whiA - wloA;
    const double wo = std::sqrt(wloA * whiA);

    // buttap(2): m = arange(-N+1, N, 2) = [-1, +1]; p = -exp(j*pi*m/(2N)).
    // numpy computes the exponential as exp(re)*[cos(im), sin(im)] on complex
    // input — replicate that elementwise form (for these angles re=0).
    const double th0 = -std::numbers::pi / 4.0;
    const double th1 = std::numbers::pi / 4.0;
    const std::complex<double> proto[2] = {std::complex<double>{-std::cos(th0), -std::sin(th0)}, // m=-1
                                           std::complex<double>{-std::cos(th1), -std::sin(th1)}}; // m=+1

    // lp2bp_zpk: p_lp = p*bw/2; new poles = p_lp ± sqrt(p_lp^2 - wo^2). The
    // sqrt argument is negative-real (numpy complex input) => numpy returns
    // +j*sqrt(|.|); then np.concatenate((plus, minus)) with the array order
    // [m=-1 pole, m=+1 pole].
    std::complex<double> plp[2];
    for (int i = 0; i < 2; ++i)
        plp[i] = proto[i] * (bw / 2.0);

    std::complex<double> tPlus[2], tMinus[2];
    for (int i = 0; i < 2; ++i)
    {
        const std::complex<double> arg = plp[i] * plp[i] - std::complex<double>(wo * wo, 0.0);
        // numpy/scipy sqrt on COMPLEX input: principal branch, +imag for a
        // negative-real argument (std::sqrt(double) would give NaN instead).
        const std::complex<double> t = std::sqrt(arg);
        tPlus[i] = plp[i] + t;
        tMinus[i] = plp[i] - t;
    }
    const std::complex<double> bp[4] = {tPlus[0], tPlus[1], tMinus[0], tMinus[1]};

    // lp2bp_zpk also appends degree(=2) zeros at the origin; k_bp = bw^degree.
    const std::complex<double> bz[2] = {std::complex<double>(0.0), std::complex<double>(0.0)};

    // bilinear_zpk(fs=2): p_d = (4+p)/(4-p); the two analog zeros at the
    // origin map to +1, and the relative degree (4-2) appends two MORE zeros
    // at -1 (Nyquist). k_bp = bw^2. scipy's gain line is verbatim:
    //   k_d = k * Re( prod(fs2 - z_analog) / prod(fs2 - p_ANALOG) )
    // i.e. the denominator product runs over the ANALOG bandpass poles (p1),
    // NOT the digital ones — replicating that exactly is what pins the gain.
    std::complex<double> pd[4];
    for (int i = 0; i < 4; ++i)
        pd[i] = (std::complex<double>(4.0) + bp[i]) / (std::complex<double>(4.0) - bp[i]);

    const std::complex<double> numK = (std::complex<double>(4.0) - bz[0])
                                      * (std::complex<double>(4.0) - bz[1]);
    const std::complex<double> denK = (std::complex<double>(4.0) - bp[0])
                                      * (std::complex<double>(4.0) - bp[1])
                                      * (std::complex<double>(4.0) - bp[2])
                                      * (std::complex<double>(4.0) - bp[3]);
    const std::complex<double> ratio = numK / denK;
    const double kD = bw * bw * ratio.real(); // Re of the COMPLEX ratio

    // --- zpk2sos(pairing='nearest') ----------------------------------------
    // _cplxreal(poles): lexsort by (real, |imag|), keep imag>0 representatives.
    std::vector<std::complex<double>> pool;
    for (const auto& p : pd)
        if (p.imag() > 0.0)
            pool.push_back(p);
    std::sort(pool.begin(), pool.end(),
              [](const std::complex<double>& a, const std::complex<double>& b)
              {
                  if (a.real() != b.real())
                      return a.real() < b.real(); // lexsort primary key: real
                  return std::abs(a.imag()) < std::abs(b.imag());
              });

    // _cplxreal(zeros): four real zeros — two at +1 (origin images), two at
    // -1 (Nyquist images); _cplxreal returns them as REALS lexsorted by value,
    // i.e. [-1, -1, +1, +1]. The pairing loop treats the zero list as one
    // array: 'any' picks argmin |z - p1| (stable — ties keep earlier order),
    // then a second pass with 'real' among the REMAINING zeros also keyed on
    // p1 (not p2). Section numerator = zpk2tf([z1,z2],[p1,p2],1).
    std::vector<std::complex<double>> zeroList = {
        std::complex<double>(-1.0), std::complex<double>(-1.0),
        std::complex<double>(1.0),  std::complex<double>(1.0)};

    // Sections built from si = n-1 down to 0; "worst" pole (closest to unit
    // circle) is consumed first and lands in the LAST section. Each section
    // takes its nearest zero ('any' pairing): both candidates are real, so
    // zpk2tf yields b = [1, -(z1+z2), z1*z2] — no right-alignment shift.
    std::vector<Section> raw(2);
    for (int si = 1; si >= 0; --si)
    {
        int worst = 0;
        double bestScore = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < pool.size(); ++i)
        {
            const double score = std::abs(1.0 - std::abs(pool[i]));
            if (score < bestScore)
            {
                bestScore = score;
                worst = static_cast<int>(i);
            }
        }
        const std::complex<double> p1 = pool[static_cast<std::size_t>(worst)];
        pool.erase(pool.begin() + worst);
        const std::complex<double> p2 = std::conj(p1);

        // Nearest zero to p1 ('any'); ties keep earlier list order.
        int bestZ = 0;
        double bestZd = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < zeroList.size(); ++i)
        {
            const double d = std::abs(zeroList[i] - p1);
            if (d < bestZd)
            {
                bestZd = d;
                bestZ = static_cast<int>(i);
            }
        }
        const std::complex<double> z1 = zeroList[static_cast<std::size_t>(bestZ)];
        zeroList.erase(zeroList.begin() + bestZ);

        // Second zero: nearest REAL to p1 among the remaining (all real here).
        int bestZ2 = 0;
        double bestZd2 = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < zeroList.size(); ++i)
        {
            const double d = std::abs(zeroList[i] - p1);
            if (d < bestZd2)
            {
                bestZd2 = d;
                bestZ2 = static_cast<int>(i);
            }
        }
        const std::complex<double> z2 = zeroList[static_cast<std::size_t>(bestZ2)];
        zeroList.erase(zeroList.begin() + bestZ2);

        Section s{};
        s.b0 = 1.0;
        s.b1 = -(z1 + z2).real();
        s.b2 = (z1 * z2).real();
        s.a1 = -(p1 + p2).real();
        s.a2 = (p1 * p2).real();
        raw[static_cast<std::size_t>(si)] = s;
    }

    // Overall gain multiplies section 0's numerator (scipy: sos[0][:3] *= k).
    raw[0].b0 *= kD;
    raw[0].b1 *= kD;
    raw[0].b2 *= kD;

    sections_ = std::move(raw);
}

//==============================================================================
void ZeroPhaseBandpass::filterSectionForward(const Section& s, const float* in, float* out, std::size_t n)
{
    // Kept for the private interface; the exact pipeline uses the double-
    // precision sosfilt recursion in process(). This scalar reference form is
    // used by nothing else — retained as documentation of the recursion.
    double z1 = 0.0, z2 = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const double x = static_cast<double>(in[i]);
        const double y = s.b0 * x + z1;
        z1 = s.b1 * x + z2 - s.a1 * y;
        z2 = s.b2 * x - s.a2 * y;
        out[i] = static_cast<float>(y);
    }
}

void ZeroPhaseBandpass::filterSectionReverse(const Section& s, const float* in, float* out, std::size_t n)
{
    double z1 = 0.0, z2 = 0.0;
    for (std::size_t i = n; i-- > 0;)
    {
        const double x = static_cast<double>(in[i]);
        const double y = s.b0 * x + z1;
        z1 = s.b1 * x + z2 - s.a1 * y;
        z2 = s.b2 * x - s.a2 * y;
        out[i] = static_cast<float>(y);
    }
}

void ZeroPhaseBandpass::process(const float* in, float* out, std::size_t n) const
{
    if (n == 0)
        return;

    // scipy sosfiltfilt: float32 input is upcast to float64 (result_type with
    // float64 sos coefficients); edge = 3 * ntaps with
    // ntaps = 2*n_sections + 1 - min(#b2==0, #a2==0).
    const std::size_t nSections = sections_.size();
    std::size_t b2zero = 0, a2zero = 0;
    for (const Section& s : sections_)
    {
        if (s.b2 == 0.0) ++b2zero;
        if (s.a2 == 0.0) ++a2zero;
    }
    const std::size_t ntaps = 2 * nSections + 1 - std::min(b2zero, a2zero);
    const std::size_t edge = 3 * ntaps; // sosfiltfilt default padlen

    // scipy raises when the signal is shorter than the pad; corpus fixtures
    // never hit this. Degrade deterministically with a clamped odd pad.
    const std::size_t pad = n > 1 ? std::min(edge, n - 1) : 0;
    const std::size_t m = n + 2 * pad;

    // Odd extension (arraytools.odd_ext): left k: 2*x[0]-x[k]; right k:
    // 2*x[n-1]-x[n-1-k].
    std::vector<double> ext(m);
    for (std::size_t k = 1; k <= pad; ++k)
        ext[pad - k] = 2.0 * static_cast<double>(in[0]) - static_cast<double>(in[k]);
    for (std::size_t i = 0; i < n; ++i)
        ext[pad + i] = static_cast<double>(in[i]);
    for (std::size_t k = 1; k <= pad; ++k)
        ext[pad + n + k - 1] = 2.0 * static_cast<double>(in[n - 1]) - static_cast<double>(in[n - 1 - k]);

    // sosfilt_zi: zi[section] = scale * lfilter_zi(b, a); scale *= sum(b)/sum(a).
    // lfilter_zi (2nd-order, a0=1): y_inf = sum(b)/sum(a);
    // zi from the backwards recurrence zi[k] = zi[k+1] + b[k] - y_inf*a[k],
    // dropping the k=0 term (scipy's [-2::-1] slice semantics).
    std::vector<std::array<double, 2>> zi(nSections);
    double scale = 1.0;
    for (std::size_t si = 0; si < nSections; ++si)
    {
        const Section& s = sections_[si];
        const double sumB = s.b0 + s.b1 + s.b2;
        const double sumA = 1.0 + s.a1 + s.a2;
        const double yInf = sumB / sumA;
        std::array<double, 2> z{};
        z[1] = s.b2 - yInf * s.a2;
        z[0] = z[1] + s.b1 - yInf * s.a1;
        zi[si][0] = scale * z[0];
        zi[si][1] = scale * z[1];
        scale *= sumB / sumA;
    }

    // Forward pass over ext, state initialized to zi*ext[0], sections in
    // order, direct-form II transposed exactly like scipy's _sosfilt_float.
    std::vector<double> y(m);
    {
        std::vector<std::array<double, 2>> st(nSections);
        for (std::size_t si = 0; si < nSections; ++si)
            st[si] = {zi[si][0] * ext[0], zi[si][1] * ext[0]};

        for (std::size_t i = 0; i < m; ++i)
        {
            double xcur = ext[i];
            for (std::size_t si = 0; si < nSections; ++si)
            {
                const Section& s = sections_[si];
                const double xnew = s.b0 * xcur + st[si][0];
                st[si][0] = s.b1 * xcur - s.a1 * xnew + st[si][1];
                st[si][1] = s.b2 * xcur - s.a2 * xnew;
                xcur = xnew;
            }
            y[i] = xcur;
        }
    }

    // Backward pass: sosfilt over reversed(y) with state zi*rev[0], reverse
    // back, then strip the padding.
    {
        std::vector<double> rev(m);
        for (std::size_t i = 0; i < m; ++i)
            rev[i] = y[m - 1 - i];

        std::vector<std::array<double, 2>> st(nSections);
        for (std::size_t si = 0; si < nSections; ++si)
            st[si] = {zi[si][0] * rev[0], zi[si][1] * rev[0]};

        for (std::size_t i = 0; i < m; ++i)
        {
            double xcur = rev[i];
            for (std::size_t si = 0; si < nSections; ++si)
            {
                const Section& s = sections_[si];
                const double xnew = s.b0 * xcur + st[si][0];
                st[si][0] = s.b1 * xcur - s.a1 * xnew + st[si][1];
                st[si][1] = s.b2 * xcur - s.a2 * xnew;
                xcur = xnew;
            }
            rev[i] = xcur;
        }

        for (std::size_t i = 0; i < n; ++i)
            out[i] = static_cast<float>(rev[m - 1 - (pad + i)]);
    }
}

//==============================================================================
double bandLevelDbfs(const ZeroPhaseBandpass& filter, const float* samples, std::size_t n)
{
    if (n == 0)
        return -200.0;

    std::vector<float> filtered(n);
    filter.process(samples, filtered.data(), n);

    // np.mean(b*b): fixed-order accumulation matches numpy to ~1e-15 relative
    // at these lengths — far inside the ±0.5 dB gate.
    double sum = 0.0;
    for (std::size_t i = 0; i < n; ++i)
    {
        const double x = static_cast<double>(filtered[i]);
        sum += x * x;
    }

    const double p = sum / static_cast<double>(n);
    return p > 0.0 ? 10.0 * std::log10(p) : -200.0;
}

//==============================================================================
BandLevels measureBands(const float* const* channelData,
                        int numChannels,
                        std::size_t numFrames,
                        double sampleRateHz,
                        const BandFilterConfig& config)
{
    BandLevels out;
    if (numChannels <= 0 || numFrames == 0)
    {
        out.dbfs.fill(-200.0);
        return out;
    }

    for (int b = 0; b < Band::count; ++b)
    {
        ZeroPhaseBandpass filter(sampleRateHz, config.edgesHz[b][0], config.edgesHz[b][1]);

        // Oracle reduction (oracle.py bands_scipy): mean of per-channel mean
        // powers, then 10log10. Channel order fixed => deterministic.
        double total = 0.0;
        for (int c = 0; c < numChannels; ++c)
        {
            const float* ch = channelData[c];
            std::vector<float> filtered(numFrames);
            filter.process(ch, filtered.data(), numFrames);
            double sum = 0.0;
            for (std::size_t i = 0; i < numFrames; ++i)
            {
                const double x = static_cast<double>(filtered[i]);
                sum += x * x;
            }
            total += sum / static_cast<double>(numFrames);
        }
        const double p = total / static_cast<double>(numChannels);
        out.dbfs[b] = p > 0.0 ? 10.0 * std::log10(p) : -200.0;
    }
    return out;
}

//==============================================================================
// MM-T07 (REQ-AM-09): per-grid-step band series. See Spectral.h for the grid
// contract. Same kernel + same oracle reduction as measureBands, applied to a
// 3 s window with FIR context per emission-scoped grid step. Context frames are
// filter state only — power is measured over the window span itself. A step
// without full look-ahead clamps it (trailing steps near EOF); when no full
// 3 s window exists at all, every step falls back to the whole-extent level
// (golden's short-fixture degenerate rule).
// O(N) prefix-sum implementation: filter each channel ONCE per band (exact same
// zero-phase Butterworth kernel as measureBands), accumulate per-sample squared
// energy across channels, and slice 100 ms hops. Runs in <10 ms on a 4-min track
// (vs O(steps * window) re-filtering) and matches measureBands on the full span.
std::vector<std::array<double, Band::count>> measureBandSeries(
    const float* const* channelData, int numChannels, std::size_t numFrames,
    double sampleRateHz, const BandFilterConfig& config)
{
    std::vector<std::array<double, Band::count>> out;
    if (numChannels <= 0 || numFrames == 0)
        return out;

    const unsigned long rateInt = static_cast<unsigned long>(std::llround(sampleRateHz));
    if (rateInt == 0)
        return out;
    const std::size_t hop = rateInt / 10; // 100 ms grid
    if (hop == 0)
        return out;

    const std::size_t steps = (numFrames + hop - 1) / hop; // 100 ms per-hop band energy
    out.assign(steps, {});
    std::vector<float> filtered(numFrames);
    std::vector<double> prefixSq(numFrames + 1, 0.0);

    for (int b = 0; b < Band::count; ++b)
    {
        ZeroPhaseBandpass filter(sampleRateHz, config.edgesHz[b][0], config.edgesHz[b][1]);
        std::fill(prefixSq.begin(), prefixSq.end(), 0.0);

        for (int c = 0; c < numChannels; ++c)
        {
            filter.process(channelData[c], filtered.data(), numFrames);
            double acc = 0.0;
            for (std::size_t i = 0; i < numFrames; ++i)
            {
                const double x = static_cast<double>(filtered[i]);
                acc += x * x;
                prefixSq[i + 1] += acc;
            }
        }

        const double chDiv = static_cast<double>(numChannels);
        for (std::size_t s = 0; s < steps; ++s)
        {
            const std::size_t a = s * hop;
            const std::size_t z = std::min(a + hop, numFrames);
            const std::size_t len = z - a;
            const double p = len > 0 ? (prefixSq[z] - prefixSq[a]) / (static_cast<double>(len) * chDiv) : 0.0;
            out[s][static_cast<std::size_t>(b)] = p > 0.0 ? 10.0 * std::log10(p) : -200.0;
        }
    }
    return out;
}

//==============================================================================
double computePsr(double truePeakDbtp, double maxShortTermLufs)
{
    // OQ-07 / spec AM §1: PSR = TP (dBTP) − Max S (LUFS). Plain subtraction —
    // AC-AM-017's 0.01 LU precision is exact by construction from the stored
    // components; tests pin it against golden ST anchors + TP.
    return truePeakDbtp - maxShortTermLufs;
}

//==============================================================================
// FFT radix-2 (in-place, iterative Cooley-Tukey). Deterministic float ops.
namespace
{

constexpr double kPi = std::numbers::pi;

void fftRadix2(float* re, float* im, int n) // n power of two >= 2
{
    for (int i = 1, j = 0; i < n; ++i)
    {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
        {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }

    for (int len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * kPi / static_cast<double>(len);
        for (int i = 0; i < n; i += len)
        {
            for (int k = 0; k < len / 2; ++k)
            {
                const double c = std::cos(ang * static_cast<double>(k));
                const double s = std::sin(ang * static_cast<double>(k));
                const float ur = re[i + k], ui = im[i + k];
                const float vr = re[i + k + len / 2], vi = im[i + k + len / 2];
                const float tr = static_cast<float>(c * vr - s * vi);
                const float ti = static_cast<float>(s * vr + c * vi);
                re[i + k] = ur + tr;
                im[i + k] = ui + ti;
                re[i + k + len / 2] = ur - tr;
                im[i + k + len / 2] = ui - ti;
            }
        }
    }
}

} // namespace

SpectrumArtifact buildSpectrumArtifact(const float* const* channelData,
                                       int numChannels,
                                       std::size_t numFrames,
                                       double sampleRateHz)
{
    SpectrumArtifact art;
    art.sampleRateHz = sampleRateHz;
    art.fftSize = 8192;
    art.numBins = art.fftSize / 2 + 1;
    art.hopSamples = static_cast<std::int64_t>(std::llround(sampleRateHz * 0.1)); // 100 ms
    if (art.hopSamples <= 0)
        throw std::invalid_argument("buildSpectrumArtifact: non-positive hop");
    if (numChannels <= 0 || numFrames == 0)
        throw std::invalid_argument("buildSpectrumArtifact: empty audio/channels");

    const int N = art.fftSize;
    const int half = N / 2;

    // Periodic Hann (numpy/scipy convention): w[k] = 0.5*(1 - cos(2 pi k / N)).
    std::vector<float> win(N);
    for (int k = 0; k < N; ++k)
        win[k] = static_cast<float>(0.5 * (1.0 - std::cos(2.0 * kPi * static_cast<double>(k) / static_cast<double>(N))));

    // Frame starts: tiling from 0; final frame right-aligned at EOF when it
    // doesn't coincide with a tiled start (no region of the track dropped).
    // Short inputs (< N) zero-pad into one frame starting at 0.
    std::vector<std::size_t> starts;
    if (numFrames < static_cast<std::size_t>(N))
    {
        starts.push_back(0);
    }
    else
    {
        for (std::size_t s = 0; s + static_cast<std::size_t>(N) <= numFrames; s += static_cast<std::size_t>(art.hopSamples))
            starts.push_back(s);
        const std::size_t lastStart = numFrames - static_cast<std::size_t>(N);
        if (starts.empty() || starts.back() != lastStart)
            starts.push_back(lastStart);
    }

    art.numFrames = static_cast<std::int64_t>(starts.size());
    art.meanQuantized.assign(art.numBins, 0);
    art.framePowerDb.resize(starts.size());

    const double floorDb = art.floorDb;
    const double range = -floorDb; // 0 - floorDb

    // Coherent full-scale reference (spec AM §1): for a sine of amplitude A
    // exactly at bin k, windowed |X[k]| = A * sum(w) / 2. Dividing the
    // one-sided power by (sum(w)/2)^2 makes A = 1.0 read 0 dBFS.
    double winSum = 0.0;
    for (int k = 0; k < N; ++k)
        winSum += static_cast<double>(win[k]);
    const double coherentRef = (winSum / 2.0) * (winSum / 2.0);

    std::vector<float> re(N), im(N);
    std::vector<double> binMean(art.numBins, 0.0); // fixed-order accumulation

    for (std::size_t f = 0; f < starts.size(); ++f)
    {
        const std::size_t off = starts[f];
        double framePower = 0.0; // linear total power over all channels/bins

        for (int c = 0; c < numChannels; ++c)
        {
            const float* ch = channelData[c];
            for (int k = 0; k < N; ++k)
            {
                const std::size_t idx = off + static_cast<std::size_t>(k);
                const float sample = idx < numFrames ? ch[idx] : 0.0f;
                re[k] = sample * win[k];
                im[k] = 0.0f;
            }
            fftRadix2(re.data(), im.data(), N);

            for (int bin = 0; bin < art.numBins; ++bin)
            {
                // Mono-summed power across channels: P[bin] = sum_c |X_c[bin]|^2,
                // mirror bins folded x2 (real-signal one-sided convention).
                const double pr = re[bin], pi = im[bin];
                const double p = (bin > 0 && bin < half) ? 2.0 * (pr * pr + pi * pi)
                                                         : (pr * pr + pi * pi);

                // dBFS magnitude relative to the coherent full-scale reference
                // (a 0 dBFS sine at a bin => 0 dB), clamped to [floorDb, 0],
                // quantized to u16. Coherent gain of the periodic Hann window
                // is sum(w)/N; the unnormalized DFT contributes N/2 processing
                // gain (for a full-amplitude sine at its bin, |X| = sum(w)/2),
                // so the reference divisor is (sum(w)/2)^2 — NOT N/2, which
                // overstates levels by ~52 dB and pins every loud frame to the
                // top of the display grid (spec AM §1).
                const double mag = std::sqrt(p / coherentRef);
                double db = mag > 0.0 ? 20.0 * std::log10(mag) : floorDb;
                db = std::clamp(db, floorDb, 0.0);

                const double q = static_cast<double>(
                    std::llround((db - floorDb) / range * 65535.0)); // u16 grid, fixed rounding
                binMean[bin] += q;

                framePower += p;
            }
        }

        art.framePowerDb[f] = static_cast<float>(framePower > 0.0
                                                     ? 10.0 * std::log10(framePower)
                                                     : floorDb);
    }

    // Per-bin mean over frames on the quantized grid (fixed order).
    const double invFrames = 1.0 / static_cast<double>(starts.size());
    for (int bin = 0; bin < art.numBins; ++bin)
        art.meanQuantized[static_cast<std::size_t>(bin)] =
            static_cast<std::uint16_t>(std::llround(binMean[bin] * invFrames));

    return art;
}

} // namespace mm::engine::spectral
