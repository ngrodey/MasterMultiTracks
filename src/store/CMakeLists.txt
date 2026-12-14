# src/store — STO lane. Schema/DAO/migrations arrive in MM-T08 (storage-schema.md
# DDL verbatim); this scaffold ships the OQ-10 alert-threshold config (card scope:
# "threshold config file (OQ-10 defaults)") and links the vendored SQLite.
add_library(mm_store STATIC
    src/thresholds.cpp
    src/store_skeleton.cpp
    src/schema.cpp
    src/series_codec.cpp
    src/store.cpp
    src/repositories.cpp
)
target_include_directories(mm_store PUBLIC include)
target_link_libraries(mm_store PUBLIC
    mm_sqlite3
    mm_juce_gui_runtime
)
if(MSVC)
    target_compile_options(mm_store PRIVATE /W4 /utf-8)
endif()
