# src/scan — STO lane. MM-T09 folder scanner (enumerate + filter + pairing
# per OQ-03/EC-AM-01..04 + recursive discography + mixed-folder payload).
# The decoder facade is the metadata probe (JUCE stays behind its pimpl).
add_library(mm_scan STATIC
    src/scanner.cpp
    src/pairing.cpp
    src/refresh_service.cpp
)
target_include_directories(mm_scan PUBLIC include)
target_link_libraries(mm_scan PUBLIC
    mm_decoder
    mm_engine_pipeline
    mm_store
)
if(MSVC)
    target_compile_options(mm_scan PRIVATE /W4 /utf-8)
endif()
