# tests/store — STO lane test mirror (MM-T01 scaffold tests). Golden ACs
# assert only against the QA fixture corpus (MM-T03) — never self-oracles
# (WORKER-DIRECTIVES SDD rule 2).
# (WORKER-DIRECTIVES SDD rule 2). One executable per test file (each carries
# its own main with exit-code == failure-count shape).
function(mm_store_test name source)
    add_executable(${name} ${source})
    target_compile_definitions(${name} PRIVATE
        MM_STORE_CONFIG_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../src/store/config"
    )
    target_link_libraries(${name} PRIVATE
        mm_store
        mm_sqlite3
    )
    if(MSVC)
        target_compile_options(${name} PRIVATE /W4 /utf-8)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "unit" TIMEOUT 120)
endfunction()

mm_store_test(store-sqlite-smoke test_store_smoke.cpp)
mm_store_test(store-thresholds   test_thresholds.cpp)
# MM-T08 suite:
mm_store_test(store-schema         test_schema.cpp)
mm_store_test(store-migrations     test_migrations.cpp)
mm_store_test(store-crud           test_crud.cpp)
mm_store_test(store-runs-history   test_runs_history.cpp)
mm_store_test(store-series-codec   test_series_codec.cpp)
mm_store_test(store-cache-relocate test_cache_relocate.cpp)
