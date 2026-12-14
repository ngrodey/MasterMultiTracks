# src/ui/shell — AppController, TitleBarPanel, and MM-T01 StubDemoPanel.
add_library(mm_ui_shell STATIC
    src/StubDemoPanel.cpp
    src/AppController.cpp
    src/TitleBarPanel.cpp
)
target_include_directories(mm_ui_shell PUBLIC include)
target_link_libraries(mm_ui_shell PUBLIC
    mm_app_core
    mm_albummodel
    mm_alertengine
    mm_report
    mm_release
    mm_scan
    mm_store
    mm_player
    mm_ui_palette
)
if(MSVC)
    target_compile_options(mm_ui_shell PRIVATE /utf-8)
endif()
