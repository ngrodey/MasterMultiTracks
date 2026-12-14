// MM-T02 decoder facade unit battery (label "unit"). Exit code == failed checks.
// Covers: extension gate (AC-AM-006 unsupported-extension half), structured
// error type on corrupt fixtures, >2ch rejection per PLAN R-4, windowed
// streaming reads (clamping + determinism), never-panics contract.
// The golden corpus cross-check (AC-AM-005 decode halves) lives in
// test_decoder_golden.cpp — this file must not re-oracle against itself.
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <io.h>
#define MM_POPEN _popen
#define MM_PCLOSE _pclose
#else
#define MM_POPEN popen
#define MM_PCLOSE pclose
#endif

#include <juce_audio_formats/juce_audio_formats.h>

#include "mm/decoder/AudioFile.h"

namespace fs = std::filesystem;

namespace
{
    int failures = 0;

    void check(bool ok, const char* what)
    {
        if (!ok)
        {
            std::printf("FAIL: %s\n", what);
            ++failures;
        }
    }

    // Write a scratch file next to the test exe (build dir is writable).
    void writeFile(const fs::path& p, const char* bytes, std::size_t n)
    {
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f.write(bytes, static_cast<std::streamsize>(n));
    }

    // A .wav whose RIFF chain is garbage: extension passes the gate, content fails.
    void writeCorruptWav(const fs::path& p)
    {
        writeFile(p, "RIFF\x20\x00\x00\x00WAVEjunkjunkjunkjunkjunkjunkjunk", 36);
    }

    // Valid minimal PCM16 mono WAV (4 samples of 0x0000) built by hand so the
    // test needs no fixture dependency for error-path checks.
    void writeTinyValidWav(const fs::path& p)
    {
        unsigned char wav[44 + 8] = {};
        auto put32 = [&](int off, unsigned v) {
            wav[off] = static_cast<unsigned char>(v);
            wav[off + 1] = static_cast<unsigned char>(v >> 8);
            wav[off + 2] = static_cast<unsigned char>(v >> 16);
            wav[off + 3] = static_cast<unsigned char>(v >> 24);
        };
        auto put16 = [&](int off, unsigned v) {
            wav[off] = static_cast<unsigned char>(v);
            wav[off + 1] = static_cast<unsigned char>(v >> 8);
        };
        std::memcpy(wav + 0, "RIFF", 4);
        put32(4, 36 + 8);
        std::memcpy(wav + 8, "WAVE", 4);
        std::memcpy(wav + 12, "fmt ", 4);
        put32(16, 16);              // fmt chunk size
        put16(20, 1);               // PCM
        put16(22, 1);               // mono
        put32(24, 48000);           // rate
        put32(28, 96000);           // byte rate
        put16(32, 2);               // block align
        put16(34, 16);              // bits
        std::memcpy(wav + 36, "data", 4);
        put32(40, 8);               // 4 samples * 2 bytes
        // samples left zeroed
        writeFile(p, reinterpret_cast<const char*>(wav), sizeof(wav));
    }

    // Same layout but numChannels = 6 (5.1-style) — R-4 rejection target.
    void writeSixChannelWav(const fs::path& p)
    {
        unsigned char wav[44] = {};
        auto put32 = [&](int off, unsigned v) {
            wav[off] = static_cast<unsigned char>(v);
            wav[off + 1] = static_cast<unsigned char>(v >> 8);
            wav[off + 2] = static_cast<unsigned char>(v >> 16);
            wav[off + 3] = static_cast<unsigned char>(v >> 24);
        };
        auto put16 = [&](int off, unsigned v) {
            wav[off] = static_cast<unsigned char>(v);
            wav[off + 1] = static_cast<unsigned char>(v >> 8);
        };
        std::memcpy(wav + 0, "RIFF", 4);
        put32(4, 36);
        std::memcpy(wav + 8, "WAVE", 4);
        std::memcpy(wav + 12, "fmt ", 4);
        put32(16, 16);
        put16(20, 1);               // PCM
        put16(22, 6);               // six channels
        put32(24, 48000);
        put32(28, 576000);          // byte rate (6ch * 16-bit * 48k)
        put16(32, 12);              // block align
        put16(34, 16);
        std::memcpy(wav + 36, "data", 4);
        put32(40, 0);
        writeFile(p, reinterpret_cast<const char*>(wav), sizeof(wav));
    }
} // namespace

int main()
{
    using namespace mm::decoder;

    const fs::path dir = fs::temp_directory_path() / "mm_decoder_unit";
    std::error_code ec;
    fs::create_directories(dir, ec);

    AudioFormatManager mgr;

    // ---- extension gate (AC-AM-006 half: unsupported never enters decode) ----
    check(AudioFormatManager::isSupportedExtension("a/b/Track.WAV"), "ext .WAV case-insensitive");
    check(AudioFormatManager::isSupportedExtension("song.aiff"), "ext .aiff");
    check(AudioFormatManager::isSupportedExtension("song.AIF"), "ext .AIF");
    check(AudioFormatManager::isSupportedExtension("song.flac"), "ext .flac");
    check(AudioFormatManager::isSupportedExtension("song.mp3"), "ext .mp3");
    check(!AudioFormatManager::isSupportedExtension("notes.txt"), "ext .txt unsupported");
    check(!AudioFormatManager::isSupportedExtension("archive.ogg"), "ext .ogg unsupported");
    check(!AudioFormatManager::isSupportedExtension("no_extension"), "no ext unsupported");
    check(!AudioFormatManager::isSupportedExtension("folder.dirmame/file"),
          "dot in folder name is not an extension");

    // ---- unsupported extension => structured unsupportedFormat, not corrupt ----
    {
        AudioFile f;
        DecodeError err;
        check(!mgr.open((dir / "notes.txt").string(), f, &err), "open .txt rejected");
        check(err.code == DecodeErrorCode::unsupportedFormat, ".txt => unsupportedFormat");
    }

    // ---- missing file => ioError ----
    {
        AudioFile f;
        DecodeError err;
        check(!mgr.open((dir / "does_not_exist.wav").string(), f, &err), "open missing rejected");
        check(err.code == DecodeErrorCode::ioError, "missing => ioError");
    }

    // ---- corrupt fixture => structured error (card DONE criterion) ----
    {
        const auto p = dir / "corrupt.wav";
        writeCorruptWav(p);
        AudioFile f;
        DecodeError err;
        check(!mgr.open(p.string(), f, &err), "open corrupt .wav rejected");
        check(err.code == DecodeErrorCode::corruptFile, "corrupt => corruptFile");
        check(!err.message.empty(), "error carries a message");
    }

    // ---- >2 channels => structured tooManyChannels (PLAN R-4) ----
    {
        const auto p = dir / "surround.wav";
        writeSixChannelWav(p);
        AudioFile f;
        DecodeError err;
        check(!mgr.open(p.string(), f, &err), "open 6ch .wav rejected");
        check(err.code == DecodeErrorCode::tooManyChannels, "6ch => tooManyChannels");
    }

        // AIFF / FLAC container decode (facade registered formats).
        // The QA corpus ships no AIFF/FLAC fixtures yet (MM-T03 covers WAV+MP3),
        // so the unit battery round-trips them through the facade. Ground truth
        // is an ffmpeg-written external reference file — NOT our own writer —
        // so this is a real decode assertion, not self-referential. Golden ACs
        // stay corpus-only (MM-T03 harness).
        {
            const int n = 4800;

            // Externally-authored fixtures (generated by ffmpeg — the oracle's
            // own measurement tool — via tests/engine/gen_container_fixtures.py;
            // never written by our JUCE writers, so this is not self-referential):
            //   fix_conform_sine997_mono.wav  s16 mono WAV reference
            //   fix_stereo_ref.wav            s16 stereo WAV reference
            //   fix_flac_ref.flac             FLAC 16-bit stereo
            //   fix_aiff_be.aiff / _le.aiff   AIFF big-/little-endian s16
            const fs::path extFix = std::string{MM_FIXTURES_DIR} + "/../tests/engine/fixtures-ext";

            // Decode ground truth: ffmpeg f32le decode of the WAV references.
            auto ffDecodeF32 = [&](const fs::path& wav) -> std::vector<float>
            {
#if defined(_WIN32)
                const std::string cmd = "ffmpeg -hide_banner -v error -i \"" + wav.string() +
                                        "\" -f f32le - 2>NUL";
                const char* popenMode = "rb";
#else
                const std::string cmd = "ffmpeg -hide_banner -v error -i \"" + wav.string() +
                                        "\" -f f32le - 2>/dev/null";
                const char* popenMode = "r";
#endif
                std::array<char, 4096> buf{};
                std::vector<float> out;
                if (FILE* pipe = MM_POPEN(cmd.c_str(), popenMode))
                {
                    size_t got;
                    while ((got = std::fread(buf.data(), 1, buf.size(), pipe)) > 0)
                    {
                        const float* p = reinterpret_cast<const float*>(buf.data());
                        out.insert(out.end(), p, p + got / sizeof(float));
                    }
                    MM_PCLOSE(pipe);
                }
                return out;
            };

            struct ContainerCase
            {
                const char* file;
                const char* label;
                int channels;
            };
            const ContainerCase cases[] = {
                {"fix_aiff_be.aiff", "aiff", 1},
                {"fix_flac_ref.flac", "flac", 2},
            };

            for (const auto& cse : cases)
            {
                const fs::path target = fs::path(extFix) / cse.file;
                AudioFile f;
                DecodeError err;
                if (!mgr.open(target.string(), f, &err))
                {
                    check(false, (std::string{"open external fixture "} + cse.file).c_str());
                    continue;
                }
                check(f.info().channels == cse.channels,
                      (std::string{cse.label} + " metadata channels").c_str());
                const auto w = f.readWindow(0, f.info().numSamples);
                check(w.frames == f.info().numSamples,
                      (std::string{cse.label} + " full-extent window").c_str());

                // Reference decode of the same material via ffmpeg.
                const fs::path wavRef = (std::string(cse.file) == "fix_aiff_be.aiff")
                                            ? fs::path(extFix) / "fix_conform_sine997_mono.wav"
                                            : fs::path(extFix) / "fix_stereo_ref.wav";
                const auto ref = ffDecodeF32(wavRef);
                if (ref.size() != w.samples.size())
                {
                    std::printf("  DIAG %s extent: ffmpeg=%zu facade=%zu\n",
                                cse.label, ref.size(), w.samples.size());
                    check(false, (std::string{cse.label} + " decode extent matches ffmpeg").c_str());
                    continue;
                }
                // Both sides quantize the source to 16-bit; JUCE's float path is
                // left-aligned int32 (lossless for s16), ffmpeg f32le is exact.
                // Any real decode error (endianness, interleave, scaling) lands
                // far outside this band — probe-verified magnitudes were ~0.3x.
                double maxDelta = 0.0;
                size_t firstBad = 0;
                for (size_t i = 0; i < ref.size(); ++i)
                {
                    const double d = std::abs(static_cast<double>(w.samples[i]) - ref[i]);
                    if (d > maxDelta) { maxDelta = d; firstBad = i; }
                }
                if (maxDelta > 1e-3)
                    std::printf("  DIAG %s maxDelta=%.6g at %zu (facade=%.9g ffmpeg=%.9g)\n",
                                cse.label, maxDelta, firstBad, w.samples[firstBad], ref[firstBad]);
                check(maxDelta <= 1e-3,
                      (std::string{cse.label} + " PCM matches ffmpeg decode within s16 band").c_str());
            }

            // AIFF endianness sanity: JUCE's own AIFF writer is big-endian by
            // construction (juce_AiffAudioFormat.cpp WriteHelper<..., BigEndian>).
            // A little-endian-authored AIFF must decode identically through the
            // facade; this pins down any sowt/little handling in the read path.
            {
                const fs::path be = fs::path(extFix) / "fix_aiff_be.aiff";
                const fs::path le = fs::path(extFix) / "fix_aiff_le.aiff";
                AudioFile fb, fl;
                DecodeError eb, el;
                if (mgr.open(be.string(), fb, &eb) && mgr.open(le.string(), fl, &el))
                {
                    auto wb = fb.readWindow(0, fb.info().numSamples);
                    auto wl = fl.readWindow(0, fl.info().numSamples);
                    check(wb.samples == wl.samples,
                          "aiff big-endian and little-endian files decode identically");
                }
                else
                {
                    check(false, "open aiff BE/LE pair");
                }
            }

            // FLAC vs WAV decode equality (same source material, external files).
            {
                AudioFile wf, ff;
                if (mgr.open((fs::path(extFix) / "fix_stereo_ref.wav").string(), wf) &&
                    mgr.open((fs::path(extFix) / "fix_flac_ref.flac").string(), ff))
                {
                    auto a = wf.readWindow(0, n);
                    auto b = ff.readWindow(0, n);
                    check(a.samples == b.samples,
                          "flac decodes identical to wav reference (external files)");
                }
                else
                {
                    check(false, "open external wav/flac for equality check");
                }
            }
        }

    // ---- valid tiny WAV: metadata + windowed reads ----
    {
        const auto p = dir / "tiny.wav";
        writeTinyValidWav(p);
        AudioFile f;
        DecodeError err;
        if (check(mgr.open(p.string(), f, &err), "open tiny wav"), err)
            std::printf("  open error: %s (%s)\n", decodeErrorCodeName(err.code), err.message.c_str());

        check(f.info().channels == 1, "tiny mono channels==1");
        check(f.info().sampleRate == 48000.0, "tiny rate 48k");
        check(f.info().numSamples == 4, "tiny lengthInSamples==4");
        check(!f.info().sampleRateOutsideMvp(), "48k inside MVP band");

        // Full read.
        DecodeError rerr;
        auto w = f.readWindow(0, 4, &rerr);
        check(w.frames == 4 && w.channels == 1 && !rerr, "full window ok");
        check(w.samples.size() == 4, "window buffer size");

        // Clamped tail read: request past EOF yields partial, not error.
        auto w2 = f.readWindow(2, 10, &rerr);
        check(w2.frames == 2 && w2.startFrame == 2 && !rerr, "tail window clamps to extent");

        // Fully-outside read => outOfRange structured error, empty window.
        auto w3 = f.readWindow(10, 5, &rerr);
        check(rerr.code == DecodeErrorCode::outOfRange, "past-EOF => outOfRange");
        check(w3.frames == 0 && w3.samples.empty(), "out-of-range window is empty");

        // Determinism (engine purity): identical windows on repeated reads.
        auto a = f.readWindow(0, 4);
        auto b = f.readWindow(0, 4);
        check(a.samples == b.samples, "windowed reads deterministic");
    }

    // ---- streaming window walk never materializes whole file / never throws ----
    {
        const auto p = dir / "tiny.wav";
        AudioFile f;
        if (mgr.open(p.string(), f))
        {
            std::int64_t walked = 0;
            for (std::int64_t off = 0; off < f.info().numSamples; off += 2)
            {
                DecodeError rerr;
                auto w = f.readWindow(off, 2, &rerr);
                if (rerr)
                    break;
                walked += w.frames;
            }
            check(walked == f.info().numSamples, "window walk covers extent");
        }
        else
        {
            check(false, "open tiny wav for walk");
        }
    }

    // ---- never panics: garbage paths through open() return errors ----
    {
        AudioFile f;
        DecodeError err;
        check(!mgr.open("", f, &err), "empty path rejected");
        check(err.code == DecodeErrorCode::unsupportedFormat, "empty path => unsupportedFormat");
        check(!mgr.open(std::string(300, 'x') + ".wav", f, &err), "absurd path rejected");
    }

    std::printf("decoder-facade-unit: %d failure(s)\n", failures);
    return failures;
}
