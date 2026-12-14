# libebur128 v1.2.6 amalgamation shim (MIT) — upstream build system intentionally unused.
# Used by mm_engine_loudness (T04). Static build: no EBUR128_SHARED_LIBRARY define.
add_library(mm_ebur128 STATIC ebur128/ebur128.c)
target_include_directories(mm_ebur128
    PUBLIC  ${CMAKE_CURRENT_SOURCE_DIR}          # <ebur128/ebur128.h>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ebur128/queue  # bundled <sys/queue.h>
)
target_compile_features(mm_ebur128 PUBLIC c_std_99)
if(MSVC)
    target_compile_definitions(mm_ebur128 PRIVATE _CRT_SECURE_NO_WARNINGS _USE_MATH_DEFINES)
    target_compile_options(mm_ebur128 PRIVATE /W3)
else()
    target_compile_options(mm_ebur128 PRIVATE -Wall)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(mm_ebur128 PUBLIC m)
endif()
