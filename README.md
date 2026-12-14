# MasterMultiTracks

**Offline desktop album loudness, true-peak, tonal balance, and release studio** by **FreqThings**.

[![Latest Release](https://img.shields.io/github/v/release/ngrodey/MasterMultiTracks?style=flat-square&color=14b8a6)](https://github.com/ngrodey/MasterMultiTracks/releases/latest)
[![Platforms](https://img.shields.io/badge/platforms-Windows%20%7C%20macOS%20%7C%20Linux-38bdf8?style=flat-square)](https://github.com/ngrodey/MasterMultiTracks/releases)
[![C++20 / JUCE](https://img.shields.io/badge/built%20with-C%2B%2B20%20%26%20JUCE%209-818cf8?style=flat-square)](CMakeLists.txt)

MasterMultiTracks analyzes entire albums and discographies in seconds—100% offline on your machine—so you can spot loudness drift, true-peak clipping, and tonal imbalance across tracks before release.

---

## Download

Grab the latest pre-built executable from **[GitHub Releases](https://github.com/ngrodey/MasterMultiTracks/releases/latest)**:

| Platform | Download | How to Run |
|---|---|---|
| **Windows (x64)** | `MasterMultiTracks-Windows-x64.exe` | Double-click to launch. |
| **macOS (Universal — Apple Silicon & Intel)** | `MasterMultiTracks-macOS-Universal.dmg` | Open the DMG and drag `MasterMultiTracks.app` to **Applications**. |
| **Linux (x64)** | `MasterMultiTracks-Linux-x64` | Run `chmod +x MasterMultiTracks-Linux-x64 && ./MasterMultiTracks-Linux-x64`. |

---

## Features

### Analysis & Measurement
- **Fast Batch Scanning**: Drag-and-drop folders/files or use **`+ Add Tracks`** (choose individual tracks or an entire folder).
- **Multi-Format Support**: WAV, AIFF, FLAC, and MP3. Automatically pairs WAV+MP3 versions of the same song and warns when a folder mixes lossy and lossless files.
- **Industry-Standard Metrics (100% Offline)**: EBU R 128 / ITU-R BS.1770-4 Integrated LUFS, True Peak (`dBTP`), Loudness Range (`LRA`), Short-Term loudness over time, Peak-to-Short-Term Ratio (`PSR`), and 5-band tonal balance (Sub, Bass, Low-Mid, High-Mid, High).
- **Incremental Refresh**: Re-measures only files that changed on disk—stays responsive across large catalogs.

### Comparison & Consistency
- **Album-Relative Targeting**: Measures every track against your album's own mean loudness (or click **Album Target** to enter any custom LUFS target) with a live **Consistency Score** and **Loudness Spread** readout.
- **Reference Tracks & Albums**: Load single reference songs or entire reference albums to compare loudness, dynamics, bass levels, and EQ curves (`EQ`, `LUFS`, or `Both`).
- **Genre Benchmarks**: Assign genres per track or in bulk and compare against album peers, your cross-album library average, or curated industry benchmarks.
- **Actionable Alerts**: Clickable **Loud**, **Quiet**, and **Clip** filter chips, track exclusion with **A/B toggle**, and per-track alert acknowledgement.

### Spatial Producer Flow UI & Visualization
- **Obsidian-Slate Studio Interface**: Dark & Light modes with 15 curated palettes, customizable stat columns (**Views**), and persistent app-wide zoom.
- **3-Band DJ Playback Waveform**: Full-width interactive scrubbing deck with **Low** (`20–250 Hz`), **Mid** (`250 Hz–6 kHz`), and **High** (`6–20 kHz`) frequency coloring.
- **Independent Collapsible Bottom Tabs**: Expand or collapse the **3-Band Wave** and **Visual EQ** panels independently to maximize vertical tracklist space.
- **Always-On Visual EQ Spectrum**: Live 4096-pt FFT RTA overlaid with album band-mean and active reference curves (`20 Hz – 20 kHz`).
- **Scrollable Library & Track Deep-Dive Panes**: Dropdown-driven left Library drawer (`Recent Albums`, `Reference Tracks`, `Genre Comparison`, `Alerts`, `Run History & Diff`, `Cloud & Backup`) and scrollable right inspector with generous space for **Mix Suggestions & Track Tips**.

### Workflow, Release & Sync
- **Instant Non-Destructive Trim**: Drag intro/outro handles to exclude silence or fades from loudness/EQ readings without re-exporting, with **Trim A/B** and album-wide trim shortcuts.
- **Spot Markers & Reports**: Drop timestamp or frequency markers with notes and export self-contained interactive **HTML Spot Reports** or copy plain-text summaries to clipboard.
- **Release Tagging & Album Builder**: Edit ID3v2.3, WAV LIST/INFO, AIFF ID3, and FLAC Vorbis Comment metadata, embed track/album cover art, reorder tracks, and export a reviewed **Release Album ZIP**.
- **Cloud Storage & Backup**: Global or per-album sync with **Dropbox**, **Google Drive**, **Proton Drive**, or **Microsoft OneDrive**, plus portable SQLite sharing and album backup/restore.

---

## Keyboard Shortcuts

| Shortcut | Action |
|---|---|
| `Space` | Play / Pause |
| `S` | Drop timestamp Spot Marker (or hover EQ Spectrum + `S` for frequency marker) |
| `Ctrl + Shift + T` | Apply / clear current track's trim offsets across the entire album |
| `Ctrl + +` / `Ctrl + -` | Zoom UI in / out (50%–200% in 10% steps) |
| `Ctrl + 0` | Reset UI zoom to 100% |

---

## Building from Source

### Prerequisites
- **C++20** compiler (MSVC 2022+, Clang, or GCC)
- **CMake 3.21+** and **Ninja** (optional on Windows; used on Linux/macOS)
- **Python 3** & **FFmpeg** (only required if regenerating container test fixtures)
- JUCE 9.0.4 is fetched automatically via CMake `FetchContent`; `libebur128` and `sqlite3` are vendored in `third_party/`.

### Windows (MSVC x64)
```powershell
cmake --preset msvc-x64
cmake --build --preset msvc-x64-release -j
ctest --test-dir build -C Release --output-on-failure
```

### Linux (x64)
```bash
sudo apt-get install -y ninja-build pkg-config libasound2-dev libfreetype6-dev \
  libfontconfig1-dev libx11-dev libxext-dev libxinerama-dev libxrandr-dev \
  libxcursor-dev libxcomposite-dev libxi-dev libxrender-dev
bash packaging/build_linux.sh
```

### macOS (Universal — arm64 + x86_64)
```bash
brew install ninja
bash packaging/build_macos.sh
```

---

## Project Structure

```text
src/
├── app/          # ShellWindow, CommandRegistry, PanelSlot extension points, E2E harness
├── decoder/      # Audio decoding (WAV, AIFF, FLAC, MP3)
├── engine/       # BS.1770-4 loudness, true-peak, 5-band spectral & waveform pipeline
├── scan/         # Album/discography scanner, WAV+MP3 pairing, incremental refresh
├── store/        # SQLite persistence, series codec, run history & cache
├── albummodel/   # Album snapshot, target/spread math, genre benchmarks
├── alertengine/  # Loud/Quiet/Clip alerts, acknowledgements, deterministic mix suggestions
├── player/       # Integrated audio player & live FFT analyzer tap
├── report/       # Self-contained interactive HTML & plain-text Spot Report exporter
├── release/      # Metadata tagging, cover art, ZIP export, cloud sync & backup
└── ui/           # Modular JUCE panels (palette, shell, tracklist, details, trim, spots, spectrum, compare)
tests/            # Unit, golden-reference, 200-track perf, release, and full-product E2E suites
packaging/        # Windows Inno Setup, macOS DMG/plist, Linux build & desktop entry
docs/             # Architecture ADRs and product specifications
```

---

*Built by **FreqThings**.*
