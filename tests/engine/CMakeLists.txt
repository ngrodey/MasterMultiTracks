# tests/engine — ENG lane test mirror (MM-T02 decoder facade). One executable
# per test file; exit code == failure count (tests/store convention). Labels:
#   unit   -> ctest -L unit  stage
#   golden -> ctest -L golden stage; asserts ONLY against the QA oracle corpus
#             (fixtures/expected/golden.json), never self-derived values
#             (WORKER-DIRECTIVES SDD rule 2).
function(mm_decoder_test name source label)
    add_executable(${name} ${source})
    target_compile_definitions(${name} PRIVATE
        MM_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
    )
    target_link_libraries(${name} PRIVATE
        mm_decoder
        juce::juce_audio_formats   # unit test writes AIFF/FLAC fixtures via JUCE writers
    )
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /utf-8)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "${label}" TIMEOUT 300)
endfunction()

mm_decoder_test(decoder-facade-unit   test_decoder_unit.cpp   unit)
mm_decoder_test(decoder-golden-decode test_decoder_golden.cpp golden)

# MM-T04 BS.1770-4 loudness core (links mm_engine_loudness + facade for the
# golden path; golden asserts ONLY against fixtures/expected/golden.json).
function(mm_loudness_test name source label)
    add_executable(${name} ${source})
    target_compile_definitions(${name} PRIVATE
        MM_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
    )
    target_link_libraries(${name} PRIVATE
        mm_engine_loudness
        mm_decoder
        juce::juce_audio_formats   # facade link closure (unit test writes fixtures)
    )
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /utf-8)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "${label}" TIMEOUT 300)
endfunction()

mm_loudness_test(loudness-core-unit   test_loudness_unit.cpp  unit)
mm_loudness_test(loudness-golden-meas test_loudness_golden.cpp golden)

# MM-T05 true peak (AC-AM-015): golden asserts engine TP vs golden.json
# true_peak_dbtp at the corpus tolerance; unit covers synthetic physics refs,
# silence floor, per-window series + VZ-01 clip-accent classification.
mm_loudness_test(true-peak-unit       test_true_peak_unit.cpp   unit)
mm_loudness_test(true-peak-golden     test_true_peak_golden.cpp golden)

# --- MM-T06 spectral: 5-band tonal + PSR + spectrum artifact ---------------
# Links mm_engine_spectral (pure) + facade for the golden path; golden asserts
# ONLY against fixtures/expected/golden.json bands_scipy_dbfs + tolerances.
function(mm_spectral_test name source label)
    add_executable(${name} ${source})
    target_compile_definitions(${name} PRIVATE
        MM_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
    )
    target_link_libraries(${name} PRIVATE
        mm_engine_spectral
        mm_engine_loudness       # AC-AM-017: PSR = TP(golden) - Max S(engine ST series)
        mm_decoder
        juce::juce_audio_formats   # facade link closure (unit test writes fixtures)
    )
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /utf-8)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "${label}" TIMEOUT 600)
endfunction()

mm_spectral_test(spectral-unit         test_spectral_unit.cpp   unit)
mm_spectral_test(spectral-golden-tonal test_spectral_golden.cpp golden)

# --- MM-T07 pipeline: analyzeTrack() + TRIMMED_FROM_SERIES golden ------------
add_executable(analysis-bundle-golden test_analysis_bundle_golden.cpp)
target_compile_definitions(analysis-bundle-golden PRIVATE
    MM_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../fixtures"
)
target_link_libraries(analysis-bundle-golden PRIVATE
    mm_engine_pipeline
    juce::juce_audio_formats
)
if(MSVC)
    target_compile_options(analysis-bundle-golden PRIVATE /W4 /utf-8)
endif()
add_test(NAME analysis-bundle-golden COMMAND analysis-bundle-golden)
set_tests_properties(analysis-bundle-golden PROPERTIES LABELS "golden" TIMEOUT 600)
