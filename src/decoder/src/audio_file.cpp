// src/decoder facade implementation — MM-T02.
// JUCE is confined to this TU (pimpl): the public header carries plain types,
// so engine/scan lanes never see juce_audio_formats in their include graph.
//
// Purity note: uses only juce_core + juce_audio_formats (decode). No GUI, no
// network, no DB — purity_guard.py scans this directory and must stay green.
#include "mm/decoder/AudioFile.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>
#include <utility>

#include <juce_audio_formats/juce_audio_formats.h>

namespace mm::decoder
{

namespace
{

// Exactly the supported container set (REQ-AM-02). Registered explicitly rather
// than via registerFormats() so an unrelated JUCE codec can never silently
// widen the accepted set and break AC-AM-006's "unsupported extension ignored".
void registerSupportedFormats(juce::AudioFormatManager& mgr)
{
    // JUCE 9 ownership contract: the manager deletes registered formats.
    mgr.registerFormat(new juce::WavAudioFormat(), true);
    mgr.registerFormat(new juce::AiffAudioFormat(), false);
#if JUCE_USE_FLAC
    mgr.registerFormat(new juce::FlacAudioFormat(), false);
#endif
#if JUCE_USE_MP3AUDIOFORMAT
    mgr.registerFormat(new juce::MP3AudioFormat(), false);
#endif
}

// Case-insensitive extension match against the supported set.
constexpr std::array<std::string_view, 5> kSupportedExts{".wav", ".aiff", ".aif", ".flac", ".mp3"};

std::string_view extensionOf(std::string_view path) noexcept
{
    const auto dot = path.find_last_of('.');
    if (dot == std::string_view::npos)
        return {};
    // Guard against "folder.name/file" — the dot must be after any separator.
    const auto sep = path.find_last_of("/\\");
    if (sep != std::string_view::npos && dot < sep)
        return {};
    return path.substr(dot);
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) noexcept
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        const auto ca = static_cast<char>(std::tolower(static_cast<unsigned char>(a[i])));
        if (ca != static_cast<char>(std::tolower(static_cast<unsigned char>(b[i]))))
            return false;
    }
    return true;
}

juce::String toJucePath(const std::string& utf8Path)
{
    return juce::String::fromUTF8(utf8Path.data(), static_cast<int>(utf8Path.size()));
}

DecodeError makeError(DecodeErrorCode code, const std::string& message)
{
    return DecodeError{code, message};
}

} // namespace

//==============================================================================
const char* decodeErrorCodeName(DecodeErrorCode code) noexcept
{
    switch (code)
    {
        case DecodeErrorCode::ok:              return "ok";
        case DecodeErrorCode::unsupportedFormat: return "unsupported-format";
        case DecodeErrorCode::corruptFile:     return "corrupt-file";
        case DecodeErrorCode::tooManyChannels: return "too-many-channels";
        case DecodeErrorCode::ioError:         return "io-error";
        case DecodeErrorCode::outOfRange:      return "out-of-range";
        case DecodeErrorCode::readFailed:      return "read-failed";
    }
    return "unknown";
}

//==============================================================================
namespace mp3detail
{

// MP3 determinism wrapper — AC-AM-019 root cause (MM-T06/T07).
//
// JUCE 9's embedded mp3lib (MP3Decoder::MP3Reader) is NOT deterministic for
// repeated windowed reads. Two independent defects, both verified against
// juce_MP3AudioFormat.cpp @ 9.0.4:
//  (1) readSamples re-seeks only when its cached `currentPosition` differs from
//      the requested start, and a mid-read failure (drain loop hits EOF past
//      the last decodable frame) zero-fills the remainder, RETURNS FALSE, and
//      leaves currentPosition stale short of the requested end. A later read
//      starting at that stale position memcpy's from drained scratch buffers —
//      zeros or uninitialised heap for coordinates that decoded fine before.
//  (2) Even without failures, the copy path depends on where the 1152-sample
//      scratch straddles the frame grid: chunk sizes that are not multiples of
//      1152 (loudness-golden pass A 16384 vs pass B 8192) leave different
//      straddle offsets, so sequential reads return different bytes per
//      chunking. Net effect: re-measuring pair_a_mp3 / pair_c_mp3 /
//      mismatch_mp3 with a different chunking yields drifting PCM — "bit-
//      identical re-measure" can never hold on the raw reader.
//
// Canonical decode path: on first access we stream-decode the codec-visible
// extent ONCE into a float cache, then answer every readWindow with copies
// from that cache. Same bytes for any window order or chunking, and reseek
// artifacts can never reach measurement. The walk must be STRICTLY sequential
// (pos += want == always reading exactly at the reader's continuation point):
// mp3lib's seek() rewinds to a 4-frame-granular position table and
// *re-decodes* from there, so any gap or overlap between chunks makes later
// PCM depend on re-decoded history. Chunk sizes must also be multiples of
// 1152 so every chunk boundary is frame-aligned (defect 2's straddle offset
// identical everywhere). A chunk read may legitimately fail only past the
// last decodable frame; we latch that point and zero-fill the remainder, so
// the cache always covers the full codec-visible extent deterministically.
//
// Past-material policy (measured on the golden MP3 corpus 12-05): mp3lib's
// drain past the last *decodable* frame is NOT bit-stable. Its seek() clamps
// to a 4-frame-granular position table and re-decodes forward, so reads that
// land past material with different entry positions return garbage from
// partially-initialised synthesis buffers (probe: mismatch_mp3 @ 485760 =
// 1.19e19 under 16k chunking vs -4.2e-7 under 1k chunking — the pre-existing
// "drain emits bit-exact zeros" assumption was false). The cache therefore
// latches `decodedFrames` at the first chunk that fails, and everything past
// it is canonical zeros (padding is never audio material; OQ-29). Combined
// with AudioFile::setOracleExtent (measurement gates clamp to the ffmpeg
// oracle extent), no consumer can observe drain bytes at any chunking.
// WAV/AIFF/FLAC keep true streaming semantics (their readers are positionless
// or seek-correct).
//
// Extent policy (OQ-29 spec ruling, docs/specs/analysis-measurement.md): the
// facade reports its TRUE codec-visible lengthInSamples — decode truth. It
// does NOT trim to ffmpeg's oracle extent; the AC-AM-005 MP3 extent gap stays
// QA-owned. Golden gates clamp measurement input to min(numSamples, golden
// decoded_sample_count) per the OQ-29 extent rule. Measured 12-04: all three
// golden MP3 fixtures' ffmpeg oracle extents (480000/384000/384000) equal
// Xing-frame-count x 1152, so codec-visible vs oracle differ only by LAME
// padding zeros + drain garbage past the material.
//
// Memory (NFR-3): the facade's public contract already materializes whole
// windows (readWindow(0, numSamples) is used by the TP golden path), and v1
// scope pins 44.1/48 kHz stereo; a full MP3 cache at 2 channels x 4 bytes is
// strictly smaller than a whole-file window the same file already forces. The
// cache lives only while the AudioFile stays open (one analysis pass).

class CachingMp3Reader final : public juce::AudioFormatReader
{
public:
    CachingMp3Reader(std::unique_ptr<juce::AudioFormatReader> wrappedIn)
        : AudioFormatReader(wrappedIn->input, wrappedIn->getFormatName()),
          wrapped(std::move(wrappedIn))
    {
        // Mirror header metadata; steal the stream pointer so ~AudioFormatReader
        // deletes the FileInputStream exactly once (wrapped->input nulled).
        lengthInSamples   = wrapped->lengthInSamples;
        numChannels       = wrapped->numChannels;
        sampleRate        = wrapped->sampleRate;
        bitsPerSample     = wrapped->bitsPerSample;
        usesFloatingPointData = wrapped->usesFloatingPointData;
        wrapped->input    = nullptr;
    }

    ~CachingMp3Reader() override
    {
        // Release the stolen stream before `wrapped` dies (its own destructor
        // sees input == nullptr and skips the double delete).
        delete input;
        input = nullptr;
    }

protected:
    bool readSamples(int* const* destChannels, int numDestChannels,
                     int startOffsetInDestBuffer,
                     juce::int64 startSampleInFile, int numSamples) override
    {
        if (destChannels == nullptr || !ensureCache())
            return false;

        // Same beyond-extent zero-fill contract as JUCE's own readers — but
        // against the CANONICAL length (`decodedFrames`), not the header
        // extent: reads at or past the latch point are pure zeros, never
        // whatever the drain loop happened to emit there.
        int toRead = numSamples;
        juce::AudioFormatReader::clearSamplesBeyondAvailableLength(
            destChannels, numDestChannels, startOffsetInDestBuffer,
            startSampleInFile, toRead, canonicalFrames());

        if (toRead <= 0)
            return true;

        const int chans = juce::jmin(numDestChannels, static_cast<int>(numChannels));
        for (int c = 0; c < chans; ++c)
        {
            if (destChannels[c] == nullptr)
                continue;
            // JUCE's reader contract hands out `int* const*` slots even for
            // float readers (usesFloatingPointData=true); the base-class read()
            // wrapper passes float buffers through the same reinterpret cast.
            // The cache is float, so the destination slot is a float*.
            const float* src = cache.data()
                             + (startSampleInFile + startOffsetInDestBuffer) * numChannels
                             + c;
            float* dst = reinterpret_cast<float*>(destChannels[c]) + startOffsetInDestBuffer;
            for (int i = 0; i < toRead; ++i)
                dst[i] = src[static_cast<std::ptrdiff_t>(i) * numChannels];
        }
        return true;
    }

private:
    // Header extent vs canonical (decoded-material) extent. The cache is
    // allocated for the header extent; rows at or past `decodedFrames` stay
    // canonical zeros, and reads clamp against this value so drain garbage
    // can never be copied out.
    juce::int64 canonicalFrames() const noexcept
    {
        return decodedFrames >= 0 ? static_cast<juce::int64>(decodedFrames) : lengthInSamples;
    }

    bool ensureCache()
    {
        if (! cache.empty())
            return true;
        if (lengthInSamples <= 0 || numChannels == 0)
            return false;

        // Canonical path: one strictly sequential walk from sample 0 in chunks
        // that are multiples of 1152 (MP3 frame size). The first chunk starts
        // at 0, so mp3lib never re-seeks, and every chunk boundary is
        // frame-aligned, so its scratch straddle offset is identical at every
        // boundary regardless of extent arithmetic — the drift vector (defect 2)
        // is structurally excluded.
        constexpr std::int64_t kChunk = 1152 * 32; // 36864 samples, frame-aligned
        std::vector<float> full(static_cast<std::size_t>(lengthInSamples) * numChannels, 0.0f);

        std::vector<float> planar(static_cast<std::size_t>(kChunk) * numChannels);
        std::vector<float*> ptrs(numChannels);
        for (int c = 0; c < static_cast<int>(numChannels); ++c)
            ptrs[static_cast<std::size_t>(c)] = planar.data()
                                              + static_cast<std::size_t>(c) * kChunk;

        for (std::int64_t pos = 0; pos < lengthInSamples; pos += kChunk)
        {
            const std::int64_t want64 = juce::jmin<std::int64_t>(kChunk, static_cast<std::int64_t>(lengthInSamples) - pos);
            const int want = static_cast<int>(want64);
            if (! wrapped->read(ptrs.data(), static_cast<int>(numChannels), pos, want))
            {
                // The walk ran past the last decodable frame. JUCE's drain
                // emits garbage (not zeros) there and its result depends on
                // where the re-seek landed — so latch the boundary at `pos`
                // and leave every remaining row at its pre-zeroed state. A
                // failure BEFORE any decoded material stays a hard decode
                // error so the facade still reports readFailed on corrupt
                // streams.
                if (pos == 0)
                    return false;
                decodedFrames = pos;
                break;
            }

            for (int i = 0; i < want; ++i)
                for (int c = 0; c < static_cast<int>(numChannels); ++c)
                    full[static_cast<std::size_t>((pos + i) * numChannels + c)]
                        = planar[static_cast<std::size_t>(c) * kChunk
                                 + static_cast<std::size_t>(i)];

            // A chunk that ends at or past the header extent cannot have run
            // off into the unstable drain: every frame it asked for is inside
            // the Xing/TOC-counted region. Anything shorter than that (a read
            // that returned true while the stream ran dry early — JUCE's
            // empty-decoded path zero-fills and succeeds) marks where the
            // material ended; the next chunk would enter the unstable drain,
            // so latch here. Frame-aligned chunks make this latch at most one
            // kChunk coarser than the true last decodable frame; the golden
            // corpus never reaches it (Xing-count extent == fully decodable),
            // and measurement gates clamp to the oracle extent well inside it.
            if (pos + want64 < lengthInSamples && want < kChunk)
            {
                decodedFrames = pos + want64;
                break;
            }
        }

        if (decodedFrames < 0)
            decodedFrames = lengthInSamples; // walk completed over the full extent
        cache.swap(full);
        return true;
    }

    std::unique_ptr<juce::AudioFormatReader> wrapped;
    std::vector<float> cache;       // interleaved frames x channels, header extent
    std::int64_t decodedFrames = -1; // canonical read-clamp length once cached

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CachingMp3Reader)
};

} // namespace mp3detail

//==============================================================================
struct AudioFile::Impl
{
    // Reader owns its FileInputStream; unique_ptr keeps that contract explicit.
    std::unique_ptr<juce::AudioFormatReader> reader;
    AudioFileInfo info;
    // Oracle-extent clamp for readWindow (see setOracleExtent); -1 = off.
    std::int64_t oracleFrames = -1;
};

void AudioFile::setOracleExtent(std::int64_t oracleFrames) noexcept
{
    if (impl)
        impl->oracleFrames = oracleFrames;
}

AudioFile::AudioFile() = default;
AudioFile::~AudioFile() = default;
AudioFile::AudioFile(AudioFile&&) noexcept = default;
AudioFile& AudioFile::operator=(AudioFile&&) noexcept = default;

const AudioFileInfo& AudioFile::info() const noexcept
{
    static const AudioFileInfo kEmpty{};
    return impl ? impl->info : kEmpty;
}

PcmWindow AudioFile::readWindow(std::int64_t startFrame, std::int64_t frames,
                                DecodeError* error) const
{
    PcmWindow window;

    if (!impl || !impl->reader)
    {
        if (error)
            *error = makeError(DecodeErrorCode::ioError, "read on closed file");
        return window;
    }

    const int channels = static_cast<int>(impl->info.channels);
    // Effective extent: codec-visible, optionally clamped by the corpus
    // oracle extent (setOracleExtent / OQ-29). MP3 codec-visible extents run
    // past ffmpeg's trim; that tail is LAME padding whose mp3lib drain bytes
    // are not bit-stable across chunkings (see CachingMp3Reader note), so a
    // gate that declares the oracle extent can never feed it to measurement.
    std::int64_t total = impl->info.numSamples;
    if (impl->oracleFrames >= 0)
        total = std::min(total, impl->oracleFrames);

    // Hard clamp: every read handed to the reader lies fully inside the
    // effective extent. MP3's wrapper handles beyond-extent reads canonically,
    // and WAV/AIFF self-guard via clearSamplesBeyondAvailableLength — but
    // JUCE 9.0.4's FlacReader::readSamples omits that guard and its reservoir
    // memcpy can overrun the buffer on an overhanging request (probe:
    // 0xC0000005 on fix_flac_ref.flac). Clamping here keeps every container
    // inside contract; frames past `total` are simply not returned.
    total = std::min<std::int64_t>(total, static_cast<std::int64_t>(impl->reader->lengthInSamples));

    // Clamp the request into file coordinates. Fully-outside requests are an
    // explicit outOfRange error rather than silent zeros — callers iterating
    // windows need to know when they are done.
    const std::int64_t begin = std::max<std::int64_t>(0, startFrame);
    const std::int64_t end = std::min(total, startFrame + std::max<std::int64_t>(0, frames));
    if (frames <= 0 || begin >= end)
    {
        if (error)
            *error = makeError(DecodeErrorCode::outOfRange, "window outside decoded extent");
        return window;
    }

    const auto count = static_cast<int>(end - begin);
    window.channels = channels;
    window.startFrame = begin;
    window.frames = end - begin;
    window.samples.resize(static_cast<std::size_t>(count) * static_cast<std::size_t>(channels), 0.0f);

    // JUCE reads are PLANAR (one contiguous buffer per channel). Reading
    // straight into an interleaved block decodes to garbage — see README
    // "JUCE 9 reader gotcha". Read planar, then interleave into the public
    // window. numDestChannels must equal the reader's channel count; fewer
    // slots silently scrambles PCM (README gotcha #2).
    std::vector<float> planar(static_cast<std::size_t>(count) * static_cast<std::size_t>(channels));
    std::vector<float*> destChannels(static_cast<std::size_t>(channels));
    for (int c = 0; c < channels; ++c)
        destChannels[static_cast<std::size_t>(c)] = planar.data()
                                                  + static_cast<std::size_t>(c) * count;

    // JUCE 9 MP3 reader gotcha (probe-localised on mismatch_mp3, MM-T06): the
    // raw mp3lib reader is not deterministic across reseeked windows — see the
    // CachingMp3Reader note above. The facade wraps every MP3 reader in that
    // canonical whole-extent decode path, so the PCM below is cache-backed for
    // MP3 and genuinely streaming for WAV/AIFF/FLAC. No per-call seek games:
    // identical (startFrame, frames) requests return bit-identical samples by
    // construction (AC-AM-019).
    const bool ok = impl->reader->read(destChannels.data(), channels,
                                       begin, count);
    if (!ok)
    {
        // Mid-stream failure on an otherwise valid file: report, return empty.
        window.samples.clear();
        window.frames = 0;
        if (error)
            *error = makeError(DecodeErrorCode::readFailed, "window read failed mid-stream");
        return window;
    }

    // Interleave: planar[c][i] -> samples[i * channels + c].
    for (int c = 0; c < channels; ++c)
    {
        const float* src = planar.data() + static_cast<std::size_t>(c) * count;
        float* dst = window.samples.data() + c;
        for (int i = 0; i < count; ++i)
            dst[static_cast<std::size_t>(i) * channels] = src[i];
    }

    if (error)
        *error = DecodeError{};
    return window;
}

//==============================================================================
struct AudioFormatManager::Impl
{
    juce::AudioFormatManager manager;

    Impl() { registerSupportedFormats(manager); }
};

AudioFormatManager::AudioFormatManager() : impl(std::make_unique<Impl>()) {}
AudioFormatManager::~AudioFormatManager() = default;

bool AudioFormatManager::isSupportedExtension(std::string_view pathOrName) noexcept
{
    const auto ext = extensionOf(pathOrName);
    if (ext.empty())
        return false;
    for (const auto candidate : kSupportedExts)
        if (equalsIgnoreCase(ext, candidate))
            return true;
    return false;
}

bool AudioFormatManager::open(const std::string& utf8Path, AudioFile& out, DecodeError* error)
{
    if (error)
        *error = DecodeError{};

    const auto fail = [&](DecodeErrorCode code, const std::string& msg)
    {
        out = AudioFile{};  // leave the out-param in a clean closed state
        if (error)
            *error = makeError(code, msg);
        return false;
    };

    // Extension gate first: an unsupported extension is "unsupported", not
    // "corrupt" — keeps AC-AM-006's two report buckets disjoint.
    if (!isSupportedExtension(utf8Path))
        return fail(DecodeErrorCode::unsupportedFormat, "extension not in WAV/AIFF/FLAC/MP3 set");

    const juce::File file{toJucePath(utf8Path)};
    if (!file.existsAsFile())
        return fail(DecodeErrorCode::ioError, "file not found or not readable");

    // createReaderFor sniffs content against the registered formats. A nullptr
    // here means either the container failed to parse (corrupt) or it is a
    // format we deliberately do not support (e.g. .ogg renamed to .wav — also
    // reported as corrupt: extension said supported, content disagrees).
    std::unique_ptr<juce::AudioFormatReader> reader{impl->manager.createReaderFor(file)};
    if (!reader)
        return fail(DecodeErrorCode::corruptFile, "no registered decoder could parse the file");

    // R-4 / spec AM §4: >2 channels is a v1 non-goal — structured error, and
    // the failed-files report path (AC-AM-006) surfaces it per album.
    if (reader->numChannels == 0 || reader->numChannels > 2)
        return fail(DecodeErrorCode::tooManyChannels,
                    "file has more than 2 channels (v1 scope: mono/stereo only)");

    if (reader->lengthInSamples < 0 || reader->sampleRate <= 0.0)
        return fail(DecodeErrorCode::corruptFile, "header reports invalid extent or sample rate");

    auto opened = std::make_unique<AudioFile::Impl>();
    opened->info.path = utf8Path;
    opened->info.formatName = reader->getFormatName().toRawUTF8();
    opened->info.channels = static_cast<int>(reader->numChannels);
    opened->info.sampleRate = reader->sampleRate;
    opened->info.numSamples = reader->lengthInSamples;
    opened->info.usesFloatData = reader->usesFloatingPointData;
    opened->info.bitsPerSample = static_cast<int>(reader->bitsPerSample);

    // MP3 (JUCE MP3Decoder::mp3FormatName): wrap in the canonical whole-extent
    // decode path so repeated windowed reads are bit-identical (AC-AM-019).
    // Metadata above is mirrored from the raw reader before wrapping; the
    // wrapper reports identical header values.
    if (opened->info.formatName == "MP3 file")
        opened->reader = std::make_unique<mp3detail::CachingMp3Reader>(std::move(reader));
    else
        opened->reader = std::move(reader);

    out.impl = std::move(opened);
    return true;
}

} // namespace mm::decoder
