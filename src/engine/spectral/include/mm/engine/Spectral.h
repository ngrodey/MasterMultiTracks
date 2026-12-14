// src/engine/spectral — MM-T06: 5-band tonal balance + PSR + log-spaced spectrum
// artifact (PLAN §5 card MM-T06; spec AM-05 REQ-AM-05, AC-AM-017/-018; VZ-03
// display substrate per ADR-0003).
//
// Engine purity (WORKER-DIRECTIVES "Engine purity"): pure functions over
// in-memory PCM + params. No file I/O, no wall-clock, no RNG, no ambient-config
// reads, no UI/DB/network imports — the CI purity guard enforces this over
// src/engine/**. Sample rates and band edges arrive as parameters (settings
// keys live outside the engine; defaults below are OQ-08).
//
// Determinism contract (AC-AM-019): same input + same params -> bit-identical
// outputs across runs on the same machine. Every reduction here has a fixed
// accumulation order; no parallelism inside these functions.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace mm::engine::spectral
{

//==============================================================================
// Band model (spec AM §1 "Band levels (5)", OQ-08 defaults).
enum Band : int
{
    sub = 0,      // 20–60 Hz
    bass = 1,     // 60–250 Hz
    lowMid = 2,   // 250–2000 Hz
    highMid = 3,  // 2000–6000 Hz
    high = 4,     // 6000–20000 Hz
    count = 5
};

// Default edges from settings (OQ-08): lower edge of each band in Hz; the last
// band's upper edge is 20 kHz. Callers pass their own edges when settings
// override these.
inline constexpr std::array<double, Band::count> kDefaultBandLowerEdgesHz =
    {20.0, 60.0, 250.0, 2000.0, 6000.0};
inline constexpr double kDefaultBandTopEdgeHz = 20000.0;

struct BandFilterConfig
{
    // Per band: {lower, upper} Hz. Must be strictly increasing within the
    // Nyquist-safe range enforced by the filter (edges above ~0.95*Nyquist are
    // clamped exactly like the oracle does).
    std::array<std::array<double, 2>, Band::count> edgesHz = {{
        {20.0, 60.0}, {60.0, 250.0}, {250.0, 2000.0}, {2000.0, 6000.0}, {6000.0, 20000.0}}};
};

//==============================================================================
// Zero-phase band filter (spec AM §1: "zero-phase (offline IIR, forward-
// backward) 2nd-order Butterworth cascades, 4th-order effective slope").
//
// Cascade form matches the oracle's scipy sosfiltfilt bit-for-bit per section:
//   * butter(2, Wn, btype="bandpass", output="sos") — second-order sections,
//     each a 2nd-order bandpass derived from the analog Butterworth prototype;
//   * sosfiltfilt — bilinear-transformed sections applied forward then
//     backward with scipy's default (odd-padded) edge extension.
//
// Sections are stored in scipy's SOS ordering and applied in that order, so
// intermediate float32 rounding matches the oracle on IEEE-754 machines.
class ZeroPhaseBandpass
{
public:
    // Builds the cascade for [loHz, hiHz] at sampleRateHz (scipy butter(2,...)).
    // Throws std::invalid_argument on non-positive/unordered edges.
    ZeroPhaseBandpass(double sampleRateHz, double loHz, double hiHz);

    // In-place-capable zero-phase filtering: out must hold >= n samples and may
    // alias with in. Deterministic; no allocation beyond a small edge-extension
    // scratch buffer.
    void process(const float* in, float* out, std::size_t n) const;

    // One second-order section (a0 normalized to 1). Public for the
    // coefficient-derivation helper in the .cpp; not consumer surface.
    struct Section
    {
        double b0, b1, b2, a1, a2;  // a0 normalized to 1
    };

private:
    static void filterSectionForward(const Section& s, const float* in, float* out, std::size_t n);
    static void filterSectionReverse(const Section& s, const float* in, float* out, std::size_t n);

    std::vector<Section> sections_;
};

// Convenience: band level in dBFS for one channel buffer — zero-phase filter
// then 10*log10(mean square), floor -200.0 (matches oracle p==0 sentinel).
double bandLevelDbfs(const ZeroPhaseBandpass& filter, const float* samples, std::size_t n);

//==============================================================================
// Per-track tonal result: 5 band levels in dBFS (flat weighting / RMS, OQ-08).
struct BandLevels
{
    std::array<double, Band::count> dbfs = {};  // floor -200.0 for silence
};

// Multi-channel band measurement: per-channel band power averaged over
// channels, then 10log10 — exactly the oracle reduction (oracle.py
// bands_scipy). `channel(c)` returns c's contiguous planar buffer of n frames.
BandLevels measureBands(const float* const* channelData,
                        int numChannels,
                        std::size_t numFrames,
                        double sampleRateHz,
                        const BandFilterConfig& config = {});

//==============================================================================
// MM-T07 (REQ-AM-09): per-grid-step band series — the stored substrate that
// lets TRIMMED_FROM_SERIES re-window bands without decode. Grid-aligned with
// the ST series: step i covers frames [i*hop, i*hop + 3 s), hop = rate/10;
// count == floor((frames - 3*rate)/hop) + 1 (== golden expected_st_len_engine).
// Each step runs the same zero-phase bandpass kernel as measureBands over a
// 3 s window with 4 s of look-ahead context (OQ-30 emission scoping: only
// windows fully inside the extent emit; when no full window exists, every step
// falls back to the whole-extent level — golden's short-fixture degenerate
// rule). Deterministic and chunk-plan independent: pure function of extent.
std::vector<std::array<double, Band::count>> measureBandSeries(
    const float* const* channelData, int numChannels, std::size_t numFrames,
    double sampleRateHz, const BandFilterConfig& config = {});

//==============================================================================
// PSR (OQ-07 / spec AM §1): PSR = true peak (dBTP) − Max S (max short-term
// LUFS). Pure arithmetic over stored components — AC-AM-017 pins precision.
double computePsr(double truePeakDbtp, double maxShortTermLufs);

//==============================================================================
// Spectrum artifact (ADR-0003 display substrate for VZ-03 "visual EQ").
//
// STFT: 8192-point Hann window, hop quantized to 100 ms
// (hop = round(sampleRate * 0.1)), periodic-Hann samples w[k] =
// 0.5*(1 - cos(2*pi*k/N)). Frames tile from sample 0; the final frame is right-
// aligned at EOF (so short files still yield one full-window frame and no
// region of the track is silently dropped).
//
// Per frame: mono-summed power spectrum P[k] = sum_c |X_c[k]|^2 over the first
// N/2+1 bins. Frame magnitudes are dBFS relative to the coherent full-scale
// reference — 20*log10(sqrt(P[k]/(N/2))), so a 0 dBFS sine at bin k reads 0 dB
// (the unnormalized-DFT processing gain is divided out) — clamped to
// [floorDb, 0], then quantized to uint16 in [0, 65535] — the "quantized
// spectrum frames" of the card. The artifact is the per-bin mean over frames
// (energy average, not max) on that quantized grid: fixed accumulation order =>
// byte-identical re-runs.
struct SpectrumArtifact
{
    int fftSize = 8192;
    std::int64_t hopSamples = 0;      // round(rate * 0.1)
    double sampleRateHz = 0.0;
    int numBins = 4097;               // fftSize/2 + 1, bin k <-> k*rate/fftSize Hz
    std::int64_t numFrames = 0;
    double floorDb = -120.0;          // quantization floor (display range)

    // Per-bin mean of quantized frame magnitudes, row-major [bin][?]: flat,
    // length numBins. Quantized grid: q = round((dB - floorDb) / (0 - floorDb) * 65535).
    std::vector<std::uint16_t> meanQuantized;

    // Raw per-frame total power in dBFS (length numFrames, fixed order):
    // 10*log10(sum_c sum_k |X_c[k]|^2) over the same one-sided bin convention —
    // Parseval-consistent with the windowed signal energy times N. This is a
    // frame-energy diagnostic of the display substrate (ADR-0003); it is NOT
    // on the per-bin magnitude grid (per-bin dBFS magnitudes routinely exceed
    // 0 dBFS for loud narrowband frames — the [floorDb, 0] clamp applies to
    // meanQuantized only). Lets consumers rebuild alternate aggregates without
    // re-FFTs.
    std::vector<float> framePowerDb;
};

// Builds the artifact from planar channel data. Deterministic (AC-AM-019 /
// card DONE: re-run byte-identical).
SpectrumArtifact buildSpectrumArtifact(const float* const* channelData,
                                       int numChannels,
                                       std::size_t numFrames,
                                       double sampleRateHz);

} // namespace mm::engine::spectral
