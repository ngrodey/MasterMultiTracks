# SQLite 3.54.1 amalgamation (public domain) — drop-in per toolchain-probe
# ("sqlite3 CLI absent; amalgamation = PD, drop-in"). Used by mm_store (T08).
add_library(mm_sqlite3 STATIC sqlite3.c)
target_include_directories(mm_sqlite3 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(mm_sqlite3 PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_ENABLE_FTS5
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
)
if(MSVC)
    target_compile_options(mm_sqlite3 PRIVATE /W3 /wd4018 /wd4244 /wd4267 /wd4334)
else()
    target_compile_options(mm_sqlite3 PRIVATE -w)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(mm_sqlite3 PUBLIC dl pthread m)
endif()
