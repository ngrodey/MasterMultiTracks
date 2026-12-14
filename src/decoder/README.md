# MM-T02 decoder facade — ENG lane notes (src/decoder/)

Facade over `juce::AudioFormatManager` with exactly the four supported
containers registered (WAV / AIFF / FLAC / MP3), per REQ-AM-02. Public header
(`include/mm/decoder/AudioFile.h`) is JUCE-free (pimpl) so downstream lanes'
include graphs stay clean and the purity guard has a small surface to police.

## Contract

- `AudioFormatManager::open(path, out, &err)` — never throws; every failure is
  a `DecodeError{code,message}`:
  - `unsupportedFormat` — extension not in `.wav .aiff .aif .flac .mp3`
    (checked before any IO so AC-AM-006's two report buckets stay disjoint).
  - `ioError` — file missing/unreadable.
  - `corruptFile` — extension supported but no registered decoder could parse
    the content (bad RIFF chain, truncated header, renamed foreign container).
  - `tooManyChannels` — >2 channels: v1 scope rule (PLAN R-4 / spec AM §4);
    surfaces through the same failed-files path as corrupt.
- `AudioFile::readWindow(start, frames)` — windowed streaming read; clamps to
  `[0, numSamples)`, fully-outside requests return `outOfRange` (iteration
  termination signal), mid-stream failures return `readFailed`. Never
  materializes the whole file (NFR-3).

juce::AudioFormatReader::read(destChannels, numDestChannels, ...) interprets
the destination buffers as **planar** (one contiguous buffer per channel) and
de-interleaves from the file's interleaved layout using numDestChannels (the
array length). Pointers into a single interleaved block therefore decode to
garbage even when every reader channel has a slot — each "channel" buffer
re-de-interleaves the whole block. readWindow keeps a planar scratch buffer,
reads through one slot per reader channel (numDestChannels == numChannels;
passing fewer slots silently scrambles PCM), then copies into the public
interleaved PcmWindow. Verified against the golden corpus: chunked windows
stitch bit-identical to whole-file reads on all 26 fixtures after this fix.

juce::AudioFormatWriter's float->s16 path is a bit-model SHIFT, not a
scaling round: convertFloatsToInts scales by 2^31-1, then Int16 stores
(int32 >> 16) and readers decode (int16 << 16) / 0x7fffffff. Net stored code
= trunc(q * 32769 / 32768) — at most ~1 LSB below the intended grid, never
above it. Consequence: JUCE-writer -> JUCE-reader round trips are NOT
bit-exact and must not be used as decode assertions; AIFF/FLAC unit checks
decode externally-authored fixtures (tests/engine/gen_container_fixtures.py,
ffmpeg-made like the oracle) against ffmpeg's own f32le decode instead.

## Oracle semantics discovered while wiring the golden test (MM-T02)

- **MP3 decoded_sample_count is codec-dependent.** The QA oracle counts MP3s
  via ffmpeg decode (`tools/oracle/oracle.py::decode_samples`); JUCE's embedded
  mp3lib decodes LAME CBR files ~1.5 s longer (encoder padding + trailing
  silence that ffmpeg's decoder trims): 480000 expected vs 485760 measured on
  `mismatch_mp3`, both at 48 kHz. The ±0-sample golden tolerance (AC-AM-005) is
  therefore only achievable for MP3 if the facade matches ffmpeg's trimming, or
  the oracle records JUCE-visible extent. This is an **oracle-semantics gap for
  QA/orchestrator** — do not "fix" it by widening tolerances (forbidden).
- **The mp3lib padding tail past material is NOT bit-stable (measured 12-05).**
  Earlier notes here claimed the drain emits bit-exact zeros — false. JUCE's
  `MP3Stream::seek()` clamps to a 4-frame-granular position table and
  re-decodes forward, so reads landing past the last decodable frame return
  garbage from partially-initialised synthesis buffers that depends on the
  entry offset (probe: mismatch_mp3 sample @ 485760 = 1.19e19 under 16k
  chunking vs -4.2e-7 under 1k chunking). Consequence: ANY cross-chunking PCM
  comparison that straddles the material/padding boundary fails forever, at
  every chunk size. The facade's canonical MP3 cache latches `decodedFrames`
  and zero-fills past it; measurement gates pin the corpus oracle extent via
  `AudioFile::setOracleExtent(golden decoded_sample_count)` (OQ-29) so padding
  never enters measurement at any chunking.
- **JUCE `read()` clamps silently**: requests past EOF return true with zeros
  in the out-of-range tail; the facade must clamp windows itself and compare
  against `lengthInSamples` before trusting a window.

## Verification (run once per iteration)

```
cmake --build build --target mm_decoder decoder-facade-unit decoder-golden-decode --config Debug
ctest --test-dir build -C Debug -R "decoder-" --output-on-failure
```

- `decoder-facade-unit` (label unit): extension gate, corrupt fixture ->
  structured error, 6ch -> tooManyChannels, window clamping/determinism.
- `decoder-golden-decode` (label golden): all 26 corpus fixtures vs
  `fixtures/expected/golden.json`; WAV containers pass exact ±0; MP3 count/
  duration checks currently fail on the codec-gap above (see gap note).
