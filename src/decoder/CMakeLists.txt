# src/decoder — ENG lane. MM-T02 decoder facade (PLAN §5): AudioFormatManager
# facade -> f64/f32 PCM + duration + channels + rate, windowed streaming read,
# structured error type (corrupt/unsupported/>2ch per PLAN R-4), never panics.
# Public headers are JUCE-free (pimpl); juce_audio_formats is link-private to
# this target so downstream lanes' include graphs stay clean.
add_library(mm_decoder STATIC
    src/audio_file.cpp
)
target_include_directories(mm_decoder PUBLIC include)
target_link_libraries(mm_decoder PRIVATE
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
)
if(MSVC)
    target_compile_options(mm_decoder PRIVATE /W4 /utf-8)
endif()
