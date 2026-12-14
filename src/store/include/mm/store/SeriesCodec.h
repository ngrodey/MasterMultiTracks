// Series BLOB codecs (MM-T08, ADR-0003). The `series` table stores raw
// little-endian grids in separate BLOB columns (DDL comments define the
// element types): f32[] momentary/short-term/K-weighted-ms, i16[] waveform
// buckets (wave_peak = interleaved min,max pairs), i16[] wave_rms,
// 5 x f32[] band frames (band-major: band0[n], band1[n], ...), and
// uint16[cols x 256] spectrum frames (row-major, 256 bins per column).
// Counts are derived from byte length — no header, per ADR-0003 size budget.
// All encode/decode is deterministic (fixed LE, no NaN normalisation).
#pragma once

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace mm::store
{
    // Thrown on malformed/short blobs or grid-consistency violations.
    struct SeriesCodecError : std::runtime_error
    {
        using std::runtime_error::runtime_error;
    };

    // --- encoders (empty vector -> empty blob; caller may store NULL) -------
    std::vector<std::byte> encodeF32Array(const std::vector<float>& v);
    std::vector<std::byte> encodeI16Array(const std::vector<std::int16_t>& v);
    std::vector<std::byte> encodeU16Array(const std::vector<std::uint16_t>& v);

    // band_frames: band-major flat array of 5 grids, each length n
    // (bands[band][index]). Throws when grids differ in length.
    std::vector<std::byte> encodeBandFrames5(const std::vector<std::vector<float>>& bands);

    // --- decoders (size must be an exact multiple of the element size) ------
    std::vector<float> decodeF32Array(const void* blob, int nbytes);
    std::vector<std::int16_t> decodeI16Array(const void* blob, int nbytes);
    std::vector<std::uint16_t> decodeU16Array(const void* blob, int nbytes);
    std::vector<std::vector<float>> decodeBandFrames5(const void* blob, int nbytes);

    // wave_peak layout: i16 interleaved (min,max) per bucket -> n buckets.
    // Throws when the blob is not an even count of i16.
    std::vector<std::int16_t> decodeWavePeakPairs(const void* blob, int nbytes,
                                                  std::size_t& bucketCount);

    // spectrum layout: uint16 [cols x 256] row-major -> cols = nbytes/512.
    // Throws unless the blob length is a multiple of 256 elements.
    std::vector<std::uint16_t> decodeSpectrumFrames(const void* blob, int nbytes,
                                                    std::size_t& columnCount);
} // namespace mm::store
