# src/ui/spectrum — MM-T20 Visual EQ Spectrum + MM-T23 Audio Player transport bar.
add_library(mm_ui_spectrum STATIC
    src/ui_spectrum_skeleton.cpp
    src/BottomStudioBar.cpp
)
target_include_directories(mm_ui_spectrum PUBLIC include)
target_link_libraries(mm_ui_spectrum PUBLIC
    mm_app_core
    mm_ui_shell
    mm_ui_palette
)
if(MSVC)
    target_compile_options(mm_ui_spectrum PRIVATE /W4 /utf-8)
endif()
