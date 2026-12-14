# src/app — shell + extension points + e2e harness. Built by STO in MM-T01;
# ownership transfers to the UI lane after M0 (PLAN §2). Lane targets are
# force-linked (whole-archive) so their static registrars run.
add_library(mm_app_core STATIC
    src/ShellModel.cpp
)
target_include_directories(mm_app_core PUBLIC include)
target_link_libraries(mm_app_core PUBLIC
    mm_juce_gui_runtime
)
if(MSVC)
    target_compile_options(mm_app_core PRIVATE /utf-8)
endif()

# Core backend libraries (no static registrars; linked normally)
set(MM_CORE_LIBS
    mm_decoder
    mm_engine_loudness
    mm_engine_spectral
    mm_engine_waveform
    mm_engine_pipeline
    mm_store
    mm_scan
    mm_albummodel
    mm_alertengine
    mm_report
    mm_release
    mm_player
)

# Feature UI libraries (contain MM_REGISTER_FEATURE static registrars -> /WHOLEARCHIVE)
set(MM_FEATURE_LIBS
    mm_ui_compare
    mm_ui_shell
    mm_ui_tracklist
    mm_ui_details
    mm_ui_spectrum
    mm_ui_spots
    mm_ui_trim
    mm_ui_palette
)

# --- standalone app --------------------------------------------------------
set(MM_APP_SOURCES src/main.cpp)
if(WIN32)
    list(APPEND MM_APP_SOURCES resources/app.rc)
    add_executable(mm-app WIN32 ${MM_APP_SOURCES})
elseif(APPLE)
    add_executable(mm-app MACOSX_BUNDLE ${MM_APP_SOURCES})
    set_target_properties(mm-app PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/packaging/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "MasterMultiTracks"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.freqthings.mastermultitracks"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )
else()
    add_executable(mm-app ${MM_APP_SOURCES})
endif()
if(MSVC)
    target_link_options(mm-app PRIVATE "/ENTRY:mainCRTStartup")
    target_compile_options(mm-app PRIVATE /W4 /utf-8)
else()
    target_compile_options(mm-app PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
foreach(lib ${MM_FEATURE_LIBS})
    mm_link_feature(mm-app ${lib})
endforeach()
target_link_libraries(mm-app PRIVATE
    mm_app_core
    ${MM_CORE_LIBS}
)

# --- e2e harness (R-2: componentID-driven in-process harness) --------------
file(GLOB MM_E2E_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/e2e/*.cpp)
add_executable(mm-e2e-harness
    testing/harness_main.cpp
    testing/AppHarness.cpp
    testing/BootstrapTests.cpp
    ${MM_E2E_SOURCES}
)
target_include_directories(mm-e2e-harness PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/testing)
target_compile_definitions(mm-e2e-harness PRIVATE
    MM_FIXTURES_DIR="${CMAKE_SOURCE_DIR}/fixtures"
)
foreach(lib ${MM_FEATURE_LIBS})
    mm_link_feature(mm-e2e-harness ${lib})
endforeach()
target_link_libraries(mm-e2e-harness PRIVATE
    mm_app_core
    ${MM_CORE_LIBS}
)
if(MSVC)
    target_compile_options(mm-e2e-harness PRIVATE /utf-8)
else()
    target_compile_options(mm-e2e-harness PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()

add_test(NAME e2e-harness-bootstrap COMMAND mm-e2e-harness)
set_tests_properties(e2e-harness-bootstrap PROPERTIES
    LABELS "e2e"
    WORKING_DIRECTORY "$<TARGET_FILE_DIR:mm-e2e-harness>"
    TIMEOUT 120
)
