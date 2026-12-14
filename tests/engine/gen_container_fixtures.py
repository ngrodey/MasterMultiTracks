"""MM-T02: generate AIFF/FLAC decode fixtures for decoder-facade-unit.

The QA golden corpus (fixtures/expected/golden.json) ships WAV+MP3 only, so the
ENG unit battery needs externally-authored AIFF/FLAC material to assert facade
decoding against (never our own JUCE writers — that would be self-referential).
These files are derived from an existing golden fixture via ffmpeg, the same
tool the oracle uses as measurement truth.

Run:  python tests/engine/gen_container_fixtures.py
Output lands in tests/engine/fixtures-ext/ (gitignored; regenerate any time).
"""
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = HERE / "fixtures-ext"
SRC_MONO = HERE.parent.parent / "fixtures" / "audio" / "conform_sine997_mono.wav"


def run(*args: str) -> None:
    subprocess.run(["ffmpeg", "-hide_banner", "-v", "error", "-y", *args], check=True)


def main() -> None:
    OUT.mkdir(exist_ok=True)
    # s16 WAV references (decode ground truth for the container cases).
    run("-i", str(SRC_MONO), "-c:a", "pcm_s16le", str(OUT / "fix_conform_sine997_mono.wav"))
    run("-i", str(SRC_MONO), "-ac", "2", "-c:a", "pcm_s16le", str(OUT / "fix_stereo_ref.wav"))
    # FLAC (16-bit, stereo) from the stereo WAV.
    run("-i", str(OUT / "fix_stereo_ref.wav"), "-c:a", "flac", str(OUT / "fix_flac_ref.flac"))
    # AIFF big-endian and little-endian (sowt) from the mono WAV.
    run("-i", str(SRC_MONO), "-c:a", "pcm_s16be", "-f", "aiff", str(OUT / "fix_aiff_be.aiff"))
    run("-i", str(SRC_MONO), "-c:a", "pcm_s16le", "-f", "aiff", str(OUT / "fix_aiff_le.aiff"))
    print(f"fixtures written to {OUT}")


if __name__ == "__main__":
    main()
