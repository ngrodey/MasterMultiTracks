# src/engine/pipeline — MM-T07 analyze_track() orchestration + MeasurementBundle
# contract (REQ-AM-09). Lane owner edits this file, not root.
add_library(mm_engine_pipeline STATIC
    src/engine_pipeline_skeleton.cpp
    src/analyze_track.cpp
)
target_include_directories(mm_engine_pipeline PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(mm_engine_pipeline PUBLIC
    mm_decoder            # facade: decode + streaming windows (OQ-29 clamp)
    mm_engine_loudness    # loudness pass + TP tiles + OQ-33 re-gate
    mm_engine_spectral    # bands, band series, PSR, STFT spectrum artifact
    mm_engine_waveform    # peak/RMS waveform buckets
)
if(MSVC)
    target_compile_options(mm_engine_pipeline PRIVATE /W4 /utf-8)
endif()
