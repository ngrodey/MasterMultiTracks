# ADR-0001: Application stack — JUCE 9.0.4 / C++20

**Status:** Accepted (2026-12-02) · **Decider:** technical-architect · **Needs owner confirmation:** license entitlement (OQ-5)

## Context
Native Windows 10/11 x64 desktop app (offline), doing batch audio decode (WAV/AIFF/FLAC/MP3),
R128 measurement, heavy 2D rendering (tinted waveforms, always-on spectrum), embedded playback,
SQLite persistence; commercial closed-source distribution; later macOS port. Team = owner
(solopreneur DJ/producer) + AI implementation workers.

## Decision
JUCE 9.0.4 via CMake `FetchContent`, C++20, MSVC + CMake (installed), Ninja from VS install if needed.
Pin the exact version the owner's repos already build (`equinox-dpeq`, `equinox-spatial`).

## Alternatives considered
- **Rust core + Tauri** — rejected: no rustup/cargo on machine, no Rust in capability envelope, IPC
  data-marshalling for spectrum series, decode stack (symphonia) thinner for AIFF/MP3 parity.
- **Qt 6 (widgets/QML)** — rejected: no Qt installed, no track record; weaker pro audio device
  story (no ASIO); decode stack still external. Legit LGPL fallback if JUCE licensing ever fails.
- **Python + PySide6 + ffmpeg** — rejected as product path: PySide6/numpy/PyAV absent, packaging +
  perf ceiling on hundreds-of-tracks batch, GIL; **retained as dev-only measurement oracle.**
- **Electron** — not evaluated (task bounded it out; native playback/decode in Electron = ffmpeg
  runtime + worse perf profile anyway).

## Rationale (evidence-grounded)
1. Proven pipeline on this exact machine: JUCE 9.0.4 FetchContent CMake builds present in
   `equinox-dpeq/build-*`, shipped artefacts installed in the shared VST3 dir.
2. All four decode formats built into JUCE on all platforms (docs.juce.com verified) — zero
   ffmpeg runtime dependency.
3. Playback/device management is first-party (`AudioDeviceManager`, ASIO, sample-accurate seek) —
   the piece every non-JUCE candidate lacks.
4. macOS port is the same codebase (owner's plugin plan already spans MAC+WINDOWS).
5. Constraint chain accepted: JUCE EULA cost is the one recurring license line (Starter free ≤$20k,
   Indie $800 perpetual ≤$300k, Pro $3,500 perpetual) — small, capped, and required only at external
   distribution (internal dogfood is conveyance-free).

## Consequences
- C++20 build discipline, longer compile times; module-per-CMake-target partition (see
  [system-architecture](system-architecture.md)) to keep parallel workers collision-free.
- JUCE version pin = 9.0.4 until deliberate bump.
- All non-JUCE deps chosen for zero copyleft: libebur128 (MIT), SQLite (PD), flaclib (BSD-3).
- Reversal triggers recorded in [decision summary](../01-summary/decision.md).
