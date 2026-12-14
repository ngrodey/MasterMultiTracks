# src/ui/compare — MM-T15b/T19b/T29b/T30 left rail panel.
add_library(mm_ui_compare STATIC
    src/ui_compare_skeleton.cpp
    src/CompareRailPanel.cpp
)
target_include_directories(mm_ui_compare PUBLIC include)
target_link_libraries(mm_ui_compare PUBLIC
    mm_app_core
    mm_ui_shell
    mm_ui_palette
)
if(MSVC)
    target_compile_options(mm_ui_compare PRIVATE /W4 /utf-8)
endif()
