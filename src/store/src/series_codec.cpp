#include "mm/store/SeriesCodec.h"

#include <cstring>
#include <string>

namespace mm::store
{
    namespace
    {
        template <class T>
        void pushLE(std::vector<std::byte>& out, const std::vector<T>& v)
        {
            out.resize(v.size() * sizeof(T));
            if (!v.empty())
                std::memcpy(out.data(), v.data(), out.size()); // x86/ARM LE; engine is LE-only (ADR-0001)
        }

        template <class T>
        std::vector<T> readLE(const void* blob, int nbytes, const char* what)
        {
            if (nbytes < 0 || blob == nullptr)
            {
                if (nbytes == 0)
                    return {};
                throw SeriesCodecError(std::string(what) + ": null blob with nonzero length");
            }
            if (nbytes % static_cast<int>(sizeof(T)) != 0)
                throw SeriesCodecError(std::string(what) + ": length " + std::to_string(nbytes)
                                       + " is not a multiple of element size");
            std::vector<T> v(static_cast<std::size_t>(nbytes) / sizeof(T));
            if (!v.empty())
                std::memcpy(v.data(), blob, static_cast<std::size_t>(nbytes));
            return v;
        }
    } // namespace

    std::vector<std::byte> encodeF32Array(const std::vector<float>& v)
    {
        std::vector<std::byte> out;
        pushLE(out, v);
        return out;
    }

    std::vector<std::byte> encodeI16Array(const std::vector<std::int16_t>& v)
    {
        std::vector<std::byte> out;
        pushLE(out, v);
        return out;
    }

    std::vector<std::byte> encodeU16Array(const std::vector<std::uint16_t>& v)
    {
        std::vector<std::byte> out;
        pushLE(out, v);
        return out;
    }

    std::vector<std::byte> encodeBandFrames5(const std::vector<std::vector<float>>& bands)
    {
        if (bands.size() != 5)
            throw SeriesCodecError("band_frames must carry exactly 5 grids");
        const auto n = bands[0].size();
        for (const auto& b : bands)
            if (b.size() != n)
                throw SeriesCodecError("band_frames grids must share length");
        std::vector<float> flat;
        flat.reserve(n * 5);
        for (const auto& b : bands) // band-major: band0[n], band1[n], ...
            flat.insert(flat.end(), b.begin(), b.end());
        return encodeF32Array(flat);
    }

    std::vector<float> decodeF32Array(const void* blob, int nbytes)
    {
        return readLE<float>(blob, nbytes, "f32 grid");
    }

    std::vector<std::int16_t> decodeI16Array(const void* blob, int nbytes)
    {
        return readLE<std::int16_t>(blob, nbytes, "i16 grid");
    }

    std::vector<std::uint16_t> decodeU16Array(const void* blob, int nbytes)
    {
        return readLE<std::uint16_t>(blob, nbytes, "u16 grid");
    }

    std::vector<std::vector<float>> decodeBandFrames5(const void* blob, int nbytes)
    {
        const auto flat = readLE<float>(blob, nbytes, "band_frames");
        if (flat.size() % 5 != 0)
            throw SeriesCodecError("band_frames flat length not divisible by 5");
        const auto n = flat.size() / 5;
        std::vector<std::vector<float>> bands(5);
        for (std::size_t b = 0; b < 5; ++b)
            bands[b].assign(flat.begin() + static_cast<std::ptrdiff_t>(b * n),
                            flat.begin() + static_cast<std::ptrdiff_t>((b + 1) * n));
        return bands;
    }

    std::vector<std::int16_t> decodeWavePeakPairs(const void* blob, int nbytes,
                                                  std::size_t& bucketCount)
    {
        auto v = decodeI16Array(blob, nbytes);
        if (v.size() % 2 != 0)
            throw SeriesCodecError("wave_peak blob must hold (min,max) i16 pairs");
        bucketCount = v.size() / 2;
        return v;
    }

    std::vector<std::uint16_t> decodeSpectrumFrames(const void* blob, int nbytes,
                                                    std::size_t& columnCount)
    {
        auto v = decodeU16Array(blob, nbytes);
        if (v.size() % 256 != 0)
            throw SeriesCodecError("spectrum_frames must be a whole number of 256-bin columns");
        columnCount = v.size() / 256;
        return v;
    }
} // namespace mm::store
