# src/ui/tracklist — MM-T11/T13/T15b/T16/T18 virtualized tinted waveform tracklist.
add_library(mm_ui_tracklist STATIC
    src/ui_tracklist_skeleton.cpp
    src/TracklistPanel.cpp
)
target_include_directories(mm_ui_tracklist PUBLIC include)
target_link_libraries(mm_ui_tracklist PUBLIC
    mm_app_core
    mm_ui_shell
    mm_ui_palette
)
if(MSVC)
    target_compile_options(mm_ui_tracklist PRIVATE /W4 /utf-8)
endif()
