# src/alertengine — MM-T15a alert engine + MM-T27a mix suggestions rules.
add_library(mm_alertengine STATIC
    src/alertengine_skeleton.cpp
    src/alert_engine.cpp
)
target_include_directories(mm_alertengine PUBLIC include)
target_link_libraries(mm_alertengine PUBLIC
    mm_albummodel
    mm_store
)
if(MSVC)
    target_compile_options(mm_alertengine PRIVATE /W4 /utf-8)
endif()
