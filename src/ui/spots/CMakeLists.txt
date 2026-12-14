# src/ui/spots — MM-T26 Spot Markers list + note editor panel.
add_library(mm_ui_spots STATIC
    src/ui_spots_skeleton.cpp
    src/SpotsPanel.cpp
)
target_include_directories(mm_ui_spots PUBLIC include)
target_link_libraries(mm_ui_spots PUBLIC
    mm_app_core
    mm_ui_shell
    mm_ui_palette
)
if(MSVC)
    target_compile_options(mm_ui_spots PRIVATE /W4 /utf-8)
endif()
