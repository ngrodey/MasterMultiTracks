# src/engine/loudness — ENG lane. MM-T04 BS.1770-4 loudness core (PLAN §5):
# K-weighting + gating via vendored libebur128 (ADR-0002), integrated, LRA,
# momentary/ST 3 s / 100 ms grid (OQ-06); mono+stereo weights (>2ch rejected
# per R-4); -99.9 silence floor (EC-WF-02).
# Engine purity (WORKER-DIRECTIVES): no UI/DB/network links — the CI purity
# guard (.github/scripts/purity_guard.py, AC-AM-027) fails the build on violation.
add_library(mm_engine_loudness STATIC
    src/loudness_core.cpp
    src/true_peak.cpp          # MM-T05 true peak (AC-AM-015) + per-window TP
)
target_include_directories(mm_engine_loudness PUBLIC include)
target_link_libraries(mm_engine_loudness PRIVATE mm_ebur128)
if(MSVC)
    target_compile_options(mm_engine_loudness PRIVATE /W4 /utf-8)
endif()
