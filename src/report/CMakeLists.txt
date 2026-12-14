# src/report — MM-T28 self-contained interactive HTML & text Spot Report exporter.
add_library(mm_report STATIC
    src/report_skeleton.cpp
    src/spot_report.cpp
)
target_include_directories(mm_report PUBLIC include)
target_link_libraries(mm_report PUBLIC
    mm_albummodel
    mm_alertengine
    mm_store
)
if(MSVC)
    target_compile_options(mm_report PRIVATE /W4 /utf-8)
endif()
