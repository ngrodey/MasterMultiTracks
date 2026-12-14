# src/ui/details — MM-T14 Track Details pane + MM-T27b Suggestions panel.
add_library(mm_ui_details STATIC
    src/ui_details_skeleton.cpp
    src/TrackDetailsPanel.cpp
)
target_include_directories(mm_ui_details PUBLIC include)
target_link_libraries(mm_ui_details PUBLIC
    mm_app_core
    mm_ui_shell
    mm_ui_palette
    mm_ui_trim
    mm_ui_spots
)
if(MSVC)
    target_compile_options(mm_ui_details PRIVATE /W4 /utf-8)
endif()
