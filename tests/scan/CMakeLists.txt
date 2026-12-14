# tests/scan — STO lane test mirror (MM-T09 scanner/pairing, MM-T10 refresh
# will add here). One executable per test file; exit code == failure count
# (tests/store convention). Labels: unit stage; these are structural scan
# assertions over the QA corpus folders (pairing-mixed / pairing-mismatch),
# never self-oracled measurement values (golden ACs stay in tests/engine).
function(mm_scan_test name source)
    add_executable(${name} ${source})
    target_compile_definitions(${name} PRIVATE
        MM_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
    )
    target_link_libraries(${name} PRIVATE
        mm_scan
        mm_store
        mm_sqlite3
        juce::juce_audio_formats   # in-test FLAC fixture writer (EC-AM-02)
    )
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /utf-8)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit" TIMEOUT 300)
endfunction()

mm_scan_test(scan-pairing      test_scan_pairing.cpp)
mm_scan_test(scan-mixed        test_scan_mixed.cpp)
mm_scan_test(scan-discography  test_scan_discography.cpp)
mm_scan_test(scan-refresh      test_refresh_service.cpp)
