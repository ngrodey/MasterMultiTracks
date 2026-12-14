# src/engine/waveform — peak-min/max + RMS waveform bucket builder (MM-T07).
add_library(mm_engine_waveform STATIC
    src/engine_waveform_skeleton.cpp
    src/waveform.cpp
)
target_include_directories(mm_engine_waveform PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
if(MSVC)
    target_compile_options(mm_engine_waveform PRIVATE /W4 /utf-8)
endif()
