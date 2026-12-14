# src/engine/spectral — ENG lane. MM-T06 (PLAN §5): 5-band tonal balance
# (zero-phase Butterworth bandpass + band RMS), PSR arithmetic (OQ-07), and the
# STFT 8192/Hann/hop-100ms quantized spectrum artifact (ADR-0003 display
# substrate for VZ-03). AC-AM-017, AC-AM-018.
# Engine purity (WORKER-DIRECTIVES): no UI/DB/network links — the CI purity
# guard (.github/scripts/purity_guard.py, AC-AM-027) fails the build on violation.
add_library(mm_engine_spectral STATIC
    src/spectral.cpp
)
target_include_directories(mm_engine_spectral PUBLIC include)
if(MSVC)
    target_compile_options(mm_engine_spectral PRIVATE /W4 /utf-8)
endif()
