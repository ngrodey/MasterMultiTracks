# L3 Dossier — Machine Toolchain Probe (raw evidence)

Host: SOUNDWAVE · Windows 11 (MSYS uname `MSYS_NT-10.0-26300` ⇒ build 26300 = 24H2) · x64.
Probed: 2026-12-02 (this session, git-bash). Every machine claim in this pyramid cites this file.

## Compilers / build

```
$ uname -a                       → MSYS_NT-10.0-26300 SOUNDWAVE 3.6.10 ... x86_64 Msys
$ vswhere -all -products '*' -property displayName
    Visual Studio Community 2022
$ vswhere ... -property installationVersion
    17.5.33530.505
$ ls "C:/Program Files/Microsoft Visual Studio/2022"      → Community
$ ls ".../VC/Tools/MSVC"                                  → 14.35.32215
$ ls "C:/Program Files (x86)/Windows Kits/10/Include"     → 10.0.22000.0
$ cmake --version                → cmake version 4.4.4
$ ninja --version                → command not found (standalone)
$ ls "C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE/CommonExtensions/Microsoft/CMake/Ninja/ninja.exe"
    → EXISTS (VS-bundled ninja usable via PATH)
$ git --version                  → git 2.56.1.windows.1
```

## Audio / runtimes

```
$ ffmpeg -version  → ffmpeg 8.0.1-full_build-www.gyan.dev, built with gcc 15.2.0,
                     configuration includes --enable-gpl --enable-version3 --enable-static
                     (⇒ GPL-enabled FULL build: dev oracle only, NOT shippable)
$ ffprobe -version → 8.0.1-full_build (same)
$ node --version ; npm --version → v22.23.2 / 10.9.8
$ python --version → Python 3.14.9 (python3 same)
$ python -m pip list | grep -Ei 'pyside|pyqt|pyav|^av |ffmpeg|numpy|scipy|pyloudnorm|soundfile|matplotlib'
    → (empty — NONE of PySide6/PyQt/PyAV/numpy/scipy/pyloudnorm/soundfile installed)
$ rustup --version → command not found
$ cargo --version  → command not found
$ qmake --version  → command not found ; ls C:/Qt → absent
$ sqlite3 --version → command not found (embed amalgamation instead — public domain)
```

## JUCE-proven toolchain (the decisive evidence)

```
$ ls "C:/Program Files/Common Files/VST3" | grep equinox
    equinox-dpeq-plugin.vst3
    equinox-spatial-plugin.vst3
$ ls "H:/AI Projects"            → equinox-dpeq, equinox-dpeq-wt-425415e, equinox-spatial, BittyV5, Keybow2040, ...
$ grep -m2 -i juce "H:/AI Projects/equinox-dpeq/CMakeLists.txt"
    JUCE
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/9.0.4.zip
$ grep -m2 -i juce "H:/AI Projects/equinox-spatial/CMakeLists.txt"   → same (9.0.4)
$ find "H:/AI Projects/equinox-dpeq" -maxdepth 3 -name JuceLibraryCode -o -iname "JUCE*" -type d
    .../build-attr-f80/equinox-dpeq-plugin_artefacts/JuceLibraryCode
    .../build-bisect-3cf4/_deps/juce-src  (+ multiple build trees with _deps/juce-build)
$ cat "H:/VSTDevelopment/IDEA.md"
    "Projects that will develop VST tools that will be used in various DAWs on MAC and WINDOWS"
$ ls "$APPDATA/JUCE"             → absent (no Projucer; repos use CMake, not Projucer)
```

## Interpretation ledger

| Claim in L1/L2 | Evidence above |
|---|---|
| MSVC + CMake installed and current enough for JUCE 9 | VS 17.5 / MSVC 14.35 / SDK 10.0.22000 / CMake 4.4.4 |
| "JUCE toolchain proven on this machine" | JUCE 9.0.4 FetchContent + built artefacts + installed VST3s (owner-authored) |
| Rust/Tauri path starts from zero toolchain | rustup/cargo absent |
| Qt path starts from zero install | qmake absent, C:/Qt absent |
| Python prototyping path starts from zero deps | pip grep empty |
| ffmpeg is a usable *oracle* but not shippable as-installed | 8.0.1 gyan FULL GPL static build |
| SQLite via embedding, not system CLI | sqlite3 CLI absent; amalgamation = PD, drop-in |

## SOURCES
Commands above were run directly on this machine in this session; output is verbatim except
whitespace/path-shortening for layout. External (non-machine) license/API facts cited in the
pyramid carry their own URL sources in [stack-evaluation](../02-analysis/stack-evaluation.md) SOURCES.
