# MasterMultiTracks — root build (lane map: docs/PLAN.md §2; stack: ADR-0001 JUCE 9.0.4 / C++20)
# Lane discipline: this file is STO-owned and frozen after M0 except by STO cards.
# Each lane directory carries its own CMakeLists.txt so lanes never edit this root.
cmake_minimum_required(VERSION 3.21)
project(MasterMultiTracks VERSION 1.0.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW) # FetchContent URL timestamps = extraction time
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE 9.0.4 FetchContent — pattern cloned from equinox-dpeq (toolchain-proven
# on this machine, docs/architecture/03-dossiers/toolchain-probe.md)
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(
    JUCE
    URL https://github.com/juce-framework/JUCE/archive/refs/tags/9.0.4.zip
)
FetchContent_MakeAvailable(JUCE)

# Disable libcurl & OS web browser deps globally across all JUCE targets
# (including mm_decoder and tests) so Linux/macOS builds stay 100% offline.
add_compile_definitions(JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)

enable_testing()

# ---------------------------------------------------------------------------
# mm_link_feature: static-init registrars (CommandRegistry / PanelSlot
# extension points, PLAN §2 "Extension points") live in each feature lane's
# own target. MSVC dead-strips unused static-init TUs from static libs, so
# shell consumers must force-link them with /WHOLEARCHIVE. Feature lanes
# register commands/panels from their own targets — nobody edits src/app.
# ---------------------------------------------------------------------------
function(mm_link_feature shell_target feature_lib)
    if(MSVC)
        target_link_libraries(${shell_target} PRIVATE ${feature_lib})
        target_link_options(${shell_target} PRIVATE "/WHOLEARCHIVE:$<TARGET_FILE:${feature_lib}>")
    elseif(APPLE)
        target_link_libraries(${shell_target} PRIVATE "-Wl,-force_load,$<TARGET_FILE:${feature_lib}>" ${feature_lib})
    elseif(UNIX)
        target_link_libraries(${shell_target} PRIVATE "-Wl,--whole-archive" $<TARGET_FILE:${feature_lib}> "-Wl,--no-whole-archive" ${feature_lib})
    endif()
endfunction()

# Vendored zero-copyleft deps (ADR-0001 consequences)
add_subdirectory(third_party/libebur128)
add_subdirectory(third_party/sqlite3)

# Single compiled JUCE GUI+Audio runtime static library so JUCE module sources
# compile ONCE instead of into every UI static library (prevents LNK2005 under
# /WHOLEARCHIVE and makes incremental builds ~10x faster). Pure engine targets
# (src/decoder, src/engine) never link this target.
add_library(mm_juce_gui_runtime STATIC src/app/src/juce_runtime_anchor.cpp)
# Offline Desktop V1: disable libcurl & OS web browser deps so Linux/macOS builds stay lean & 100% offline.
set(MM_JUCE_PLATFORM_LIBS)
if(APPLE)
    foreach(fw Cocoa Foundation CoreAudio AudioToolbox CoreMIDI CoreFoundation CoreGraphics CoreText QuartzCore Metal MetalKit Accelerate IOKit Security WebKit UniformTypeIdentifiers)
        find_library(MM_FW_${fw} ${fw})
        if(MM_FW_${fw})
            list(APPEND MM_JUCE_PLATFORM_LIBS ${MM_FW_${fw}})
        endif()
    endforeach()
elseif(UNIX)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(MM_LINUX_DEPS QUIET alsa freetype2 fontconfig x11 xext xinerama xrandr xcursor xcomposite xi xrender)
    endif()
    list(APPEND MM_JUCE_PLATFORM_LIBS ${MM_LINUX_DEPS_LIBRARIES} dl pthread)
    if(MM_LINUX_DEPS_LIBRARY_DIRS)
        target_link_directories(mm_juce_gui_runtime PUBLIC ${MM_LINUX_DEPS_LIBRARY_DIRS})
    endif()
endif()

target_link_libraries(mm_juce_gui_runtime PRIVATE
    juce::juce_gui_extra
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_recommended_config_flags
)
target_link_libraries(mm_juce_gui_runtime PUBLIC
    ${MM_JUCE_PLATFORM_LIBS}
)
target_include_directories(mm_juce_gui_runtime PUBLIC
    ${juce_SOURCE_DIR}/modules
    ${MM_LINUX_DEPS_INCLUDE_DIRS}
)
target_compile_definitions(mm_juce_gui_runtime PUBLIC
    JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    JUCE_DISABLE_JUCE_VERSION_PRINTING=1
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_USE_CURL=0
    JUCE_WEB_BROWSER=0
    JUCE_MODULE_AVAILABLE_juce_core=1
    JUCE_MODULE_AVAILABLE_juce_data_structures=1
    JUCE_MODULE_AVAILABLE_juce_events=1
    JUCE_MODULE_AVAILABLE_juce_graphics=1
    JUCE_MODULE_AVAILABLE_juce_gui_basics=1
    JUCE_MODULE_AVAILABLE_juce_gui_extra=1
    JUCE_MODULE_AVAILABLE_juce_audio_basics=1
    JUCE_MODULE_AVAILABLE_juce_audio_devices=1
    JUCE_MODULE_AVAILABLE_juce_audio_formats=1
    JUCE_WEBVIEW_INTEROP_LIBRARY_VERSION="1.0.0"
)
if(MSVC)
    target_compile_options(mm_juce_gui_runtime PRIVATE /utf-8)
else()
    target_compile_options(mm_juce_gui_runtime PRIVATE -fPIC -Wall -Wextra -Wno-unused-parameter)
endif()

# --- lane skeletons (PLAN §2 target map; one target per lane directory) ----
add_subdirectory(src/store)          # STO
add_subdirectory(src/scan)           # STO
add_subdirectory(src/decoder)        # ENG
add_subdirectory(src/engine/loudness)   # ENG
add_subdirectory(src/engine/spectral)   # ENG
add_subdirectory(src/engine/waveform)   # ENG
add_subdirectory(src/engine/pipeline)   # ENG
add_subdirectory(src/albummodel)     # CTX
add_subdirectory(src/alertengine)    # CTX
add_subdirectory(src/report)         # CTX
add_subdirectory(src/release)        # UI/Release packaging, cloud sync & backup
add_subdirectory(src/ui/compare)     # CTX
add_subdirectory(src/ui/shell)       # UI (holds the MM-T01 demo stub registrar)
add_subdirectory(src/ui/tracklist)   # UI
add_subdirectory(src/ui/details)     # UI
add_subdirectory(src/ui/spectrum)    # UI
add_subdirectory(src/ui/spots)       # UI
add_subdirectory(src/ui/trim)        # UI
add_subdirectory(src/ui/palette)     # UI
add_subdirectory(src/player)         # UI (ENG per §4 rebalance for T23; dir owner UI)

# App shell + extension points + e2e harness (built by STO in MM-T01;
# src/app ownership transfers to the UI lane after M0)
add_subdirectory(src/app)

# --- test mirrors ----------------------------------------------------------
add_subdirectory(tests/store)        # lane tests/ dirs mirror src/; other lanes
                                     # add their tests/<lane>/CMakeLists.txt in
                                     # their own cards (scaffold leaves them empty)
add_subdirectory(tests/scan)         # STO lane tests (MM-T09/T10 scanner/refresh)
add_subdirectory(tests/engine)       # ENG lane tests (MM-T02..T07 engine)
add_subdirectory(tests/compare)      # CTX/core tests (MM-T12/T15a/T19a/T21/T23/T27a/T28/T30)
add_subdirectory(tests/release)      # Tagging, Artwork, Zip, Cloud Sync & Backup tests

message(STATUS "MasterMultiTracks scaffold configured (MM-T01)")
