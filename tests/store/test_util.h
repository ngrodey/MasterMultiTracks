// Shared STO-lane test helpers: exit code == number of failed checks.
#pragma once

#include <cstdio>
#include <filesystem>
#include <string>

#include "mm/store/Store.h"

namespace tst
{
    inline int failures = 0;

    // Unbuffered stdout from program start (crash/hang location must survive).
    inline const bool g_unbuffered = (setvbuf(stdout, nullptr, _IONBF, 0) == 0);

    inline void check(bool ok, const char* what)
    {
        (void)g_unbuffered;
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok)
            ++failures;
    }

    // Unique temp DB file; cleaned up (incl. -wal/-shm) on scope exit.
    class TempDb
    {
    public:
        explicit TempDb(const char* tag)
            : path((std::filesystem::temp_directory_path()
                    / (std::string("mm_store_test_") + tag + "_" + std::to_string(counter()++)))
                       .string())
        {
            setvbuf(stdout, nullptr, _IONBF, 0); // survive timeout kills
        }
        ~TempDb()
        {
            std::error_code ec;
            for (const char* suffix : {"", "-wal", "-shm"})
                std::filesystem::remove(path + suffix, ec);
        }
        const std::string& file() const { return path; }

    private:
        static int& counter()
        {
            static int c = 0;
            return c;
        }
        std::string path;
    };

    inline void done(const char* name)
    {
        std::printf("%s: %d failure(s)\n", name, failures);
        return;
    }
} // namespace tst
