#include "mm/engine/Waveform.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mm::engine::waveform
{
namespace
{
std::int16_t quantizeSigned(double v) noexcept
{
    if (!std::isfinite(v))
        return 0;
    const double clamped = std::clamp(v, -1.0, 1.0);
    const long long q = std::llround(clamped * 32767.0);
    return static_cast<std::int16_t>(std::clamp<long long>(q, -32768, 32767));
}

std::int16_t quantizeRms(double rms) noexcept
{
    if (!std::isfinite(rms) || rms <= 0.0)
        return 0;
    const double clamped = std::clamp(rms, 0.0, 1.0);
    const long long q = std::llround(clamped * 32767.0);
    return static_cast<std::int16_t>(std::clamp<long long>(q, 0, 32767));
}
} // namespace

WaveformSeries buildWaveformBuckets(const float* interleaved,
                                    std::size_t frames,
                                    int channels,
                                    std::size_t targetBuckets)
{
    WaveformSeries out;
    if (interleaved == nullptr || frames == 0 || channels <= 0 || targetBuckets == 0)
        return out;

    const std::size_t buckets = std::min(targetBuckets, frames);
    out.bucketCount = buckets;
    out.wavePeak.resize(buckets * 2, 0);
    out.waveRms.resize(buckets, 0);

    const std::size_t ch = static_cast<std::size_t>(channels);
    for (std::size_t b = 0; b < buckets; ++b)
    {
        const std::size_t start = (b * frames) / buckets;
        const std::size_t end = std::max(start + 1, ((b + 1) * frames) / buckets);

        double lo = 1.0;
        double hi = -1.0;
        double sqSum = 0.0;
        std::size_t sampleCount = 0;

        for (std::size_t f = start; f < end; ++f)
        {
            const std::size_t base = f * ch;
            for (std::size_t c = 0; c < ch; ++c)
            {
                const float raw = interleaved[base + c];
                const double s = std::isfinite(raw) ? static_cast<double>(raw) : 0.0;
                if (s < lo) lo = s;
                if (s > hi) hi = s;
                sqSum += s * s;
                ++sampleCount;
            }
        }

        out.wavePeak[b * 2] = quantizeSigned(lo);
        out.wavePeak[b * 2 + 1] = quantizeSigned(hi);
        const double rms = sampleCount > 0 ? std::sqrt(sqSum / static_cast<double>(sampleCount)) : 0.0;
        out.waveRms[b] = quantizeRms(rms);
    }
    return out;
}

WaveformSeries sliceWaveformBuckets(const WaveformSeries& full,
                                    std::int64_t totalFrames,
                                    std::int64_t regionStartFrame,
                                    std::int64_t regionEndFrame)
{
    WaveformSeries out;
    if (full.bucketCount == 0 || totalFrames <= 0 || regionEndFrame <= regionStartFrame)
        return out;

    const double startFrac = std::clamp(static_cast<double>(regionStartFrame) / static_cast<double>(totalFrames), 0.0, 1.0);
    const double endFrac = std::clamp(static_cast<double>(regionEndFrame) / static_cast<double>(totalFrames), 0.0, 1.0);

    const std::size_t lo = static_cast<std::size_t>(std::floor(startFrac * static_cast<double>(full.bucketCount)));
    const std::size_t hi = std::min(full.bucketCount,
                                    std::max(lo + 1, static_cast<std::size_t>(std::ceil(endFrac * static_cast<double>(full.bucketCount)))));

    out.bucketCount = hi - lo;
    out.wavePeak.assign(full.wavePeak.begin() + static_cast<std::ptrdiff_t>(lo * 2),
                        full.wavePeak.begin() + static_cast<std::ptrdiff_t>(hi * 2));
    out.waveRms.assign(full.waveRms.begin() + static_cast<std::ptrdiff_t>(lo),
                       full.waveRms.begin() + static_cast<std::ptrdiff_t>(hi));
    return out;
}

} // namespace mm::engine::waveform
