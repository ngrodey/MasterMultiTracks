# tests/compare — CTX/UI-core unit suite (MM-T12/T15a/T19a/T21/T23/T27a/T28/T30).
add_executable(compare-suite test_compare_suite.cpp)
target_compile_definitions(compare-suite PRIVATE
    MM_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
)
target_link_libraries(compare-suite PRIVATE
    mm_albummodel
    mm_alertengine
    mm_report
    mm_ui_palette
    mm_player
    mm_scan
    mm_store
    mm_sqlite3
)
if(MSVC)
    target_compile_options(compare-suite PRIVATE /W4 /utf-8)
endif()
add_test(NAME compare-suite COMMAND compare-suite)
set_tests_properties(compare-suite PROPERTIES LABELS "unit" TIMEOUT 180)

# MM-T34: 200-track cold/warm perf + peak RSS memory guard (AC-AM-024, NFR-1/3)
add_executable(perf-200-tracks test_perf_200.cpp)
target_compile_definitions(perf-200-tracks PRIVATE
    MM_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
)
target_link_libraries(perf-200-tracks PRIVATE
    mm_scan
    mm_store
    mm_sqlite3
)
if(WIN32)
    target_link_libraries(perf-200-tracks PRIVATE psapi)
endif()
if(MSVC)
    target_compile_options(perf-200-tracks PRIVATE /W4 /utf-8)
endif()
add_test(NAME perf-200-tracks COMMAND perf-200-tracks)
set_tests_properties(perf-200-tracks PROPERTIES LABELS "perf" TIMEOUT 300)
