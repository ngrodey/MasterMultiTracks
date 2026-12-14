"""Golden fixture corpus catalog — MM-T03.

Single source of truth for the corpus: file list, material design, loudness
targets, ST anchors and the AC/EC each fixture exists to serve. Consumed by
`generate_fixtures.py` (synthesis), `build_golden.py` (oracle measurement)
and `verify_golden.py` (CI gate).

Anchor contract: an anchor (name, t_s) must sit on a material segment that is
stationary for at least 3 s on BOTH sides of t_s, so the 3 s short-term window
value at that index is convention-robust (start- or end-aligned).

AC/EC coverage per the `AM` spec (docs/specs/analysis-measurement.md).
"""
from __future__ import annotations

SR = 48000

# ---------------------------------------------------------------- singles ---
# kind: sine | square | pink | gated3 | burst
SINGLES: list[dict] = [
    dict(id="conform_sine997_mono", path="audio/conform_sine997_mono.wav",
         kind="sine", ch=1, freq=997.0, dur=10.0, amp_db=-20.0,
         design=dict(note="BS.1770-4 test tone; K-weighting ~0 dB at 997 Hz; "
                          "serves as R 128 conformance tone (target anchor)"),
         anchors=[dict(name="mid", t_s=5.0)],
         covers=["AC-AM-013", "AC-AM-016", "AC-AM-019"]),
    dict(id="sine40_stereo", path="audio/sine_40hz_-20dbfs_stereo.wav",
         kind="sine", ch=2, freq=40.0, dur=10.0, amp_db=-20.0,
         design=dict(note="Sub-band concentration: Sub >= other bands +20 dB "
                          "(AC-AM-018); K(40 Hz) heavily attenuated"),
         anchors=[dict(name="mid", t_s=5.0)],
         covers=["AC-AM-013", "AC-AM-018"]),
    dict(id="sine1k_mono", path="audio/sine_1khz_-20dbfs_mono.wav",
         kind="sine", ch=1, freq=1000.0, dur=10.0, amp_db=-20.0,
         design=dict(note="AC-AM-013 'sine -20 dBFS'; mono decode (AC-AM-007)"),
         anchors=[dict(name="mid", t_s=5.0)],
         covers=["AC-AM-007", "AC-AM-013"]),
    dict(id="sine10k_stereo", path="audio/sine_10khz_-20dbfs_stereo.wav",
         kind="sine", ch=2, freq=10000.0, dur=10.0, amp_db=-20.0,
         design=dict(note="High-band concentration (AC-AM-018); K +4 dB shelf "
                          "makes I > RMS by ~+4 dB"),
         anchors=[dict(name="mid", t_s=5.0)],
         covers=["AC-AM-013", "AC-AM-018"]),
    dict(id="pink_-20lu_stereo", path="audio/pink_-20lu_stereo.wav",
         kind="pink", ch=2, dur=10.0, seed=101, target_lufs=-20.0,
         design=dict(note="Pink noise at -20.0 LUFS (AC-AM-013 material)"),
         anchors=[dict(name="mid", t_s=5.0)],
         covers=["AC-AM-013", "AC-AM-014"]),
    dict(id="square_0dbfs_stereo", path="audio/square_1khz_0dbfs_stereo.wav",
         kind="square", ch=2, freq=1000.0, dur=6.0, amp_db=0.0,
         design=dict(note="AC-AM-015: 0 dBFS square must read >= +0.1 dBTP "
                          "under 4x oversampling (overshoot)"),
         anchors=[dict(name="mid", t_s=3.0)],
         covers=["AC-AM-015"]),
    dict(id="gated_program_stereo", path="audio/gated_program_stereo.wav",
         kind="gated3", ch=2, dur=24.0, seed=211,
         sections=[dict(dur=8.0, target_lufs=-10.0),
                   dict(dur=8.0, target_lufs=-40.0),
                   dict(dur=8.0, target_lufs=-10.0)],
         design=dict(note="Relative-gate probe: -40 LUFS middle section sits "
                          "below the rel. gate -> I ~ -10 LUFS (AC-AM-013); "
                          "white-burst R 128 compliance material (AC-AM-013)"),
         anchors=[dict(name="loud_a", t_s=4.0),
                  dict(name="quiet_b", t_s=12.0),
                  dict(name="loud_c", t_s=20.0)],
         covers=["AC-AM-013", "AC-AM-014", "AC-AM-016"]),
    dict(id="white_burst_stereo", path="audio/white_burst_stereo.wav",
         kind="burst", ch=2, dur=16.0, seed=307, target_lufs=-20.0,
         bursts=[dict(start=2.0, dur=1.0, target_lufs=-8.0),
                 dict(start=6.0, dur=1.0, target_lufs=-8.0)],
         design=dict(note="R 128 compliance-style white-burst-over-pink-bed "
                          "(AC-AM-013)"),
         anchors=[dict(name="bed_tail", t_s=11.5)],
         covers=["AC-AM-013", "AC-AM-014"]),
]

# ---------------------------------------------------------------- album ----
# Loud/quiet 12-track fixture album (M0 gate item; feeds MM-T15a chip-set
# prediction and AC-AM-020/-021 derived stats).
ALBUM_DIR = "album-loud-quiet-12"
ALBUM_TARGETS = [-11.0, -13.0, -14.5, -15.0, -15.5, -16.0,
                 -16.0, -16.5, -17.0, -18.0, -20.0, -24.0]
ALBUM_KINDS = ["pink", "chord", "pink", "chord", "gated2", "chord",
               "pink", "gated2", "chord", "pink", "gated2", "chord"]
ALBUM_DUR = 8.0
ALBUM_TRACKS = [
    dict(id=f"track_{i + 1:02d}", path=f"{ALBUM_DIR}/track_{i + 1:02d}.wav",
         kind=k, ch=2, dur=ALBUM_DUR, seed=400 + i, target_lufs=t,
         design=dict(target_lufs=t, kind=k),
         anchors=([dict(name="mid", t_s=4.0)] if k != "gated2"
                  else [dict(name="a", t_s=3.5), dict(name="b", t_s=7.5)]),
         covers=["AC-AM-013", "AC-AM-020", "AC-AM-021"])
    for i, (t, k) in enumerate(zip(ALBUM_TARGETS, ALBUM_KINDS))
]

# ------------------------------------------------------------ pairing dirs --
# AC-AM-008/-011 + OQ-03/-04/-05: pair + unpaired MP3 (mixed folder), and
# EC-AM-01: stem match with duration delta > 2 s => not a pair.
PAIRING_MIXED: list[dict] = [
    dict(id="pair_a_wav", path="pairing-mixed/song_a.wav",
         kind="chord", ch=2, dur=8.0, seed=501, target_lufs=-16.0,
         design=dict(pair="song_a", role="lossless primary"),
         anchors=[dict(name="mid", t_s=4.0)],
         covers=["AC-AM-008", "AC-AM-009"]),
    dict(id="pair_a_mp3", path="pairing-mixed/song_a.mp3",
         kind="mp3_from", source="pair_a_wav",
         design=dict(pair="song_a", role="lossy pair member", bitrate="192k"),
         anchors=[dict(name="mid", t_s=4.0)],
         covers=["AC-AM-008", "AC-AM-009"]),
    dict(id="pair_b_wav", path="pairing-mixed/song_b.wav",
         kind="pink", ch=2, dur=8.0, seed=503, target_lufs=-16.0,
         design=dict(pair=None, role="lossless only"),
         anchors=[dict(name="mid", t_s=4.0)],
         covers=["AC-AM-011", "EC-AM-06"]),
    dict(id="pair_c_mp3", path="pairing-mixed/song_c.mp3",
         kind="mp3_scratch", mat="chord", ch=2, dur=8.0, seed=509, target_lufs=-16.0,
         design=dict(pair=None, role="unpaired lossy (mixed-folder prompt "
                          "trigger, OQ-05)"),
         anchors=[dict(name="mid", t_s=4.0)],
         covers=["AC-AM-011", "AC-AM-012", "EC-AM-06"]),
]

MISMATCH: list[dict] = [
    dict(id="mismatch_wav", path="pairing-mismatch/stem_match.wav",
         kind="chord", ch=2, dur=6.0, seed=601, target_lufs=-16.0,
         design=dict(stem="stem_match", role="short member (6 s)"),
         anchors=[dict(name="mid", t_s=3.0)],
         covers=["EC-AM-01"]),
    dict(id="mismatch_mp3", path="pairing-mismatch/stem_match.mp3",
         kind="mp3_padded", source="mismatch_wav", pad_s=4.0,
         design=dict(stem="stem_match", role="long member (10 s): duration "
                          "delta 4 s > 2 s -> NOT a pair, both flagged"),
         anchors=[dict(name="mid", t_s=3.0)],
         covers=["EC-AM-01"]),
]

ALL: list[dict] = SINGLES + ALBUM_TRACKS + PAIRING_MIXED + MISMATCH

# ------------------------------------------------- OQ-32 option (a) anchors --
# Owner directive 2026-12-11 (MM-T06 / card t_3285a849): band anchors for
# unpaired lossy fixtures are re-anchored to the PINNED-JUCE decode (JUCE
# 9.0.4 juce_audio_formats mp3lib — the codec the analyzer links), because
# mp3lib's synthesis stage diverges from ffmpeg above ~6 kHz (OQ-32 run-170:
# decodes align at lag 1105 frames — mp3lib start delay — with max |diff|
# < 1e-6 below 2 kHz; analyzer side proven-closed). The decoded PCM is
# pinned as a corpus artifact under fixtures/expected/juce/ so the anchors
# are verifiable without a JUCE toolchain in the oracle harness. Tolerances
# unchanged (band_dbfs 0.5); untouched bands remain ffmpeg-oracle anchors.
PINNED_JUCE_BAND_ANCHORS: dict[str, dict] = {
    "pair_c_mp3": dict(
        bands={"sub": -51.296, "high": -80.918},  # 3-dp, golden convention
        artifact="juce/pair_c_mp3.juce_oracle_extent.f32.zlib",
        artifact_sha256_zlib="24650089454f077ae8515e089853c36dec80ca1527148ff9b2932fef59eff3b4",
        artifact_sha256_raw="7e451bac85cbee4ed5c0a5811b01d249cf919c63bf08bfb28c1afb887ddd61f9",
        codec_visible_frames=385920,
        oracle_extent_clamp=384000,
        lag_frames=1105,
        juce_zip_sha256="71a43295805d4a2c900a2784921ea42e78e52426452fc722542fea8d24240e00",
        toolchain=("JUCE 9.0.4 juce_audio_formats (repo CMakeLists FetchContent "
                   "9.0.4.zip), MSVC VS2022 x64 C++20; decode dump via "
                   "juce::AudioFormatManager whole-extent planar read "
                   "(mp3lib is sequential-only), probe "
                   "tests/engine/standalone/t06/probe172.cpp"),
        measurement="oracle.bands_scipy on pinned-JUCE PCM (float32, clamped to decoded_sample_count)",
        cites=["OQ-32", "AC-AM-018"],
    ),
}

# ------------------------------------------------------- corpus invariants --
# Physics assertions enforced on the golden values themselves (never widened;
# these anchor the corpus against measurement drift).
INVARIANTS: list[dict] = [
    dict(id="square_tp_overshoot", fixture="square_0dbfs_stereo",
         rule="true_peak_dbtp >= 0.1",
         cites=["AC-AM-015"]),
    dict(id="k_shelf_10k_vs_1k",
         rule=("integrated(sine10k_stereo) - integrated(sine1k_mono) "
               ">= 3.0"),
         cites=["AC-AM-013"]),
    dict(id="sub_dominance_40hz", fixture="sine40_stereo",
         rule="bands.sub - max(bands.bass, bands.low_mid, bands.high_mid, "
              "bands.high) >= 20.0",
         cites=["AC-AM-018"]),
    dict(id="high_dominance_10k", fixture="sine10k_stereo",
         rule="bands.high - max(bands.sub, bands.bass, bands.low_mid, "
              "bands.high_mid) >= 20.0",
         cites=["AC-AM-018"]),
]

# Tolerance table (directive-fixed; NEVER widen to pass a test).
TOLERANCES = dict(
    engine_vs_golden=dict(integrated_lufs=0.1, short_term_lufs=0.1,
                          lra_lu=0.5, true_peak_dbtp=0.1,
                          decoded_sample_count=0, band_dbfs=0.5),
    # Corpus self-consistency: ffmpeg golden vs pyloudnorm/scipy cross-check.
    # integrated is strict BS.1770-4 in both implementations and must agree;
    # LRA is a gate/percentile algorithm and TP an interpolation grid, both
    # with known implementation variance — recorded advisory, ffmpeg truth.
    cross_check=dict(integrated_lufs=0.1, true_peak_dbtp="advisory",
                     lra_lu="advisory", st_anchor_lufs=0.2),
    regen=dict(byte_identical=True),
)
