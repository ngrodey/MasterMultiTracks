# src/albummodel — MM-T12 stats/target engine + MM-T19a references + MM-T30 diff.
add_library(mm_albummodel STATIC
    src/albummodel_skeleton.cpp
    src/album_model.cpp
)
target_include_directories(mm_albummodel PUBLIC include)
target_link_libraries(mm_albummodel PUBLIC
    mm_store
    mm_scan
    mm_engine_pipeline
)
if(MSVC)
    target_compile_options(mm_albummodel PRIVATE /W4 /utf-8)
endif()
