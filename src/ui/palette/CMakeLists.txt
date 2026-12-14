# src/ui/palette — MM-T21 palette token system (7 palettes x dark/light + tinting).
add_library(mm_ui_palette STATIC
    src/ui_palette_skeleton.cpp
    src/palette.cpp
    src/StudioLookAndFeel.cpp
)
target_include_directories(mm_ui_palette PUBLIC include)
target_link_libraries(mm_ui_palette PUBLIC
    mm_app_core
)
if(MSVC)
    target_compile_options(mm_ui_palette PRIVATE /W4 /utf-8)
endif()
