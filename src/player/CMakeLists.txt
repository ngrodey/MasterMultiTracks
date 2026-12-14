# src/player — MM-T23 integrated audio player (JUCE AudioDeviceManager + Transport).
add_library(mm_player STATIC
    src/player_skeleton.cpp
    src/audio_player.cpp
)
target_include_directories(mm_player PUBLIC include)
target_link_libraries(mm_player PUBLIC
    mm_juce_gui_runtime
)
if(MSVC)
    target_compile_options(mm_player PRIVATE /W4 /utf-8)
endif()
