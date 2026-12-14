// src/decoder — MM-T02 decoder facade (PLAN §5 card MM-T02; spec AM REQ-AM-02,
// AC-AM-005/-006/-007 decode halves; arch system-architecture.md §containers
// "decoder: AudioFormatManager (wav/aiff/flac/mp3) + windowed streaming read").
//
// Pure library boundary (WORKER-DIRECTIVES "Engine purity"): inputs = file
// paths + params, outputs = plain data structs. No UI/DB/network imports —
// CI purity guard (.github/scripts/purity_guard.py) enforces this over
// src/decoder and src/engine.
//
// This header is intentionally JUCE-free: downstream lanes (engine pipeline,
// scan, albummodel) compile against plain C++ types only; the JUCE dependency
// is an implementation detail of the facade behind a pimpl.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mm::decoder
{

//==============================================================================
// Structured decode error type — "corrupt / unsupported / >2ch per R-4".
// Every facade failure surfaces as a DecodeError; the facade never throws,
// never aborts, and never returns a half-initialized reader.
enum class DecodeErrorCode
{
    ok = 0,

    // Container/extension is not in the supported set (WAV/AIFF/FLAC/MP3).
    // AC-AM-006: unsupported-extension files are filtered out upstream by the
    // scan lane via isSupportedExtension() — they never reach decode.
    unsupportedFormat,

    // File exists but no registered decoder could parse it, or parsing failed
    // mid-stream (truncated header, bad RIFF chain, corrupt FLAC frame...).
    // AC-AM-006: these files go to the per-album "failed files" report.
    corruptFile,

    // Decoded fine but carries more than 2 channels. v1 scope rule (spec AM §4
    // table row ">2 channels", PLAN R-4 / OQ-23 amendment): marked unsupported,
    // listed in the failed-files report via this structured error.
    tooManyChannels,

    // File could not be opened at all (missing, locked, permission denied).
    ioError,

    // Requested sample range/window is outside the decoded extent.
    outOfRange,

    // A window read failed mid-stream on an otherwise valid file.
    readFailed,
};

// Human-readable message for logs/reports; never contains absolute-path
// secrets beyond the path itself (the store lane owns redaction).
const char* decodeErrorCodeName(DecodeErrorCode code) noexcept;

struct DecodeError
{
    DecodeErrorCode code = DecodeErrorCode::ok;
    std::string message;  // UTF-8, one-line, safe to show in a report row

    // A default-constructed error is "ok" so success paths can carry one
    // without branching on optional types.
    explicit operator bool() const noexcept { return code != DecodeErrorCode::ok; }
};

//==============================================================================
// Metadata snapshot returned with every open (AC-AM-005 decode half:
// sample count + duration must match the golden corpus exactly, ±0 samples).
struct AudioFileInfo
{
    std::string path;         // UTF-8 path as opened
    std::string formatName;   // "WAV" | "AIFF" | "FLAC" | "MP3" (reader-reported)

    int channels = 0;         // always 1 or 2 here (>2 => tooManyChannels error)
    double sampleRate = 0.0;  // Hz; non-44.1/48k decodes but is flagged below
    std::int64_t numSamples = 0;  // per-channel frames, exact from the container

    bool usesFloatData = false;   // true for 32-float WAV / float FLAC input bit depth
    int bitsPerSample = 0;        // informational (0 for formats that don't report it)

    double durationSeconds() const noexcept
    {
        return sampleRate > 0.0 ? static_cast<double>(numSamples) / sampleRate : 0.0;
    }

    // REQ-AM-02: "other rates decode but are flagged informational" — the
    // facade surfaces the fact; surfacing it in the UI is the app lane's job.
    bool sampleRateOutsideMvp() const noexcept
    {
        return sampleRate < 44000.0 || sampleRate > 48001.0;
    }
};

//==============================================================================
// Interleaved PCM window (planar channel pointers for direct DSP consumption).
// samples holds `frames * channels` floats in interleaved order; the facade
// fills it from JUCE's planar read output. channel(c) returns an interleaved
// stride pointer (stride == channels) — fine for scalar DSP, not for SIMD
// contiguous-buffer APIs; consumers that need planar contiguity slice their
// own copy (cheap relative to decode).
struct PcmWindow
{
    std::vector<float> samples;  // interleaved, frames x channels
    int channels = 0;
    std::int64_t startFrame = 0; // first frame of this window in file coordinates
    std::int64_t frames = 0;     // valid frames in this window (may be < requested at EOF)

    const float* channel(int c) const noexcept
    {
        return c >= 0 && c < channels ? samples.data() + static_cast<std::size_t>(c) : nullptr;
    }
};

//==============================================================================
// Opened, positioned audio file. Copy-disabled, move-enabled (single OS handle).
// All reads are windowed streaming reads — the facade never materializes a
// whole file (NFR-3: peak RSS < 1.5 GB on the NFR-1 workload).
class AudioFile
{
public:
    AudioFile();
    ~AudioFile();

    AudioFile(AudioFile&&) noexcept;
    AudioFile& operator=(AudioFile&&) noexcept;

    AudioFile(const AudioFile&) = delete;
    AudioFile& operator=(const AudioFile&) = delete;

    // Valid after a successful open() (see AudioFormatManager::open).
    const AudioFileInfo& info() const noexcept;

    // Read `frames` frames starting at `startFrame`. Clamps: [0, numSamples);
    // out-of-range requests return fewer valid frames (or outOfRange error if
    // fully outside). Returns an error Window (empty + DecodeError) on a
    // mid-stream read failure — never throws.
    PcmWindow readWindow(std::int64_t startFrame, std::int64_t frames,
                         DecodeError* error = nullptr) const;

    // AC-AM-019 extent rule (OQ-29): when a measurement gate knows the corpus
    // oracle extent for this file — golden.json's `decoded_sample_count`,
    // ffmpeg-trimmed for MP3 — it declares it here and every readWindow is
    // clamped to [0, min(numSamples, oracleFrames)). Codec padding past the
    // oracle extent (LAME drain garbage on MP3) then never reaches any
    // measurement, at ANY chunking, and cross-chunking re-measures stitch
    // bit-identically by construction. Pass -1 (or skip the call) to keep
    // plain codec-visible semantics; values >= numSamples are no-ops, so
    // lossless containers behave exactly as before. Call once after open(),
    // before any reads (golden gates: from the fixture's decoded_sample_count).
    void setOracleExtent(std::int64_t oracleFrames) noexcept;

private:
    struct Impl;  // pimpl: holds juce::AudioFormatManager/Reader; JUCE stays in the .cpp
    std::unique_ptr<Impl> impl;

    friend class AudioFormatManager;
};

//==============================================================================
// The facade. One manager instance per analysis worker thread is fine (cheap);
// it owns a registered set of exactly the four supported containers so that
// extension-vs-container sniffing stays predictable (see .cpp notes).
class AudioFormatManager
{
public:
    AudioFormatManager();
    ~AudioFormatManager();

    AudioFormatManager(const AudioFormatManager&) = delete;
    AudioFormatManager& operator=(const AudioFormatManager&) = delete;

    // True for the supported extension set (case-insensitive): .wav .aiff
    // .aif .flac .mp3. The scan lane filters folder listings with this so
    // AC-AM-006 "unsupported extension is ignored" holds at the boundary.
    static bool isSupportedExtension(std::string_view pathOrName) noexcept;

    // Open + validate a file. On failure returns false and fills `error` with
    // a structured DecodeError (unsupportedFormat / corruptFile / tooManyChannels
    // / ioError). Never throws, never aborts: any internal JUCE failure is
    // caught at this boundary and mapped to a code.
    bool open(const std::string& utf8Path, AudioFile& out, DecodeError* error = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace mm::decoder
