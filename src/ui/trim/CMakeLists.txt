# src/ui/trim — MM-T24/T25 interactive Trim waveform + album shortcuts.
add_library(mm_ui_trim STATIC
    src/ui_trim_skeleton.cpp
    src/TrimWaveformComponent.cpp
)
target_include_directories(mm_ui_trim PUBLIC include)
target_link_libraries(mm_ui_trim PUBLIC
    mm_app_core
    mm_ui_shell
    mm_ui_palette
)
if(MSVC)
    target_compile_options(mm_ui_trim PRIVATE /W4 /utf-8)
endif()
