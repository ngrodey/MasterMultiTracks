// Shared STO scan-lane test helpers: exit code == number of failed checks
// (tests/store convention). Fixture-tree builders for scanner units.
#pragma once

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace tst
{
    namespace fs = std::filesystem;

    inline int failures = 0;

    inline const bool g_unbuffered = (setvbuf(stdout, nullptr, _IONBF, 0) == 0);

    inline void check(bool ok, const std::string& what)
    {
        (void)g_unbuffered;
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        if (!ok)
            ++failures;
    }

    inline void done(const char* name)
    {
        std::printf("%s: %d failure(s)\n", name, failures);
    }

    // Unique temp directory; recursive cleanup on scope exit.
    class TempDir
    {
    public:
        explicit TempDir(const char* tag)
            : path_((fs::temp_directory_path()
                     / (std::string("mm_scan_test_") + tag + "_" + std::to_string(counter()++)))
                        .string())
        {
            std::error_code ec;
            fs::create_directories(path_, ec);
        }
        ~TempDir()
        {
            std::error_code ec;
            fs::remove_all(path_, ec);
        }
        const fs::path& path() const { return path_; }

    private:
        static int& counter()
        {
            static int c = 0;
            return c;
        }
        fs::path path_;
    };

    inline void writeFile(const fs::path& p, const char* data, std::size_t n)
    {
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f.write(data, static_cast<std::streamsize>(n));
        f.close();
    }

    inline void copyFile(const fs::path& src, const fs::path& dst)
    {
        std::error_code ec;
        fs::create_directories(dst.parent_path(), ec);
        fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
        if (ec)
            throw std::runtime_error("copyFile failed: " + dst.string());
    }

    // Minimal 44-byte-header PCM16 WAV (pattern proven in tests/engine).
    inline void writeHeaderOnlyWav(const fs::path& p, int channels, int rate)
    {
        unsigned char wav[44] = {};
        auto put32 = [&](int off, unsigned v)
        {
            wav[off] = static_cast<unsigned char>(v);
            wav[off + 1] = static_cast<unsigned char>(v >> 8);
            wav[off + 2] = static_cast<unsigned char>(v >> 16);
            wav[off + 3] = static_cast<unsigned char>(v >> 24);
        };
        auto put16 = [&](int off, unsigned v)
        {
            wav[off] = static_cast<unsigned char>(v);
            wav[off + 1] = static_cast<unsigned char>(v >> 8);
        };
        std::memcpy(wav + 0, "RIFF", 4);
        put32(4, 36);
        std::memcpy(wav + 8, "WAVE", 4);
        std::memcpy(wav + 12, "fmt ", 4);
        put32(16, 16);
        put16(20, 1); // PCM
        put16(22, static_cast<unsigned>(channels));
        put32(24, static_cast<unsigned>(rate));
        put32(28, static_cast<unsigned>(rate * channels * 2));
        put16(32, static_cast<unsigned>(channels * 2));
        put16(34, 16);
        std::memcpy(wav + 36, "data", 4);
        put32(40, 0);
        writeFile(p, reinterpret_cast<const char*>(wav), sizeof(wav));
    }

    // Garbage bytes with a supported extension (=> corruptFile probe failure).
    inline void writeJunkFile(const fs::path& p)
    {
        static const char junk[] = "\x89PNG\r\n\x1a\nNOT-AUDIO-NOT-RIFF-NOT-ID3";
        writeFile(p, junk, sizeof(junk) - 1);
    }
} // namespace tst
