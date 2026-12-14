# src/release — Release Tagging, Artwork Staging, Album Packager (ZIP),
# Cloud Storage Sync (Dropbox/Google Drive/Proton Drive/OneDrive), and
# Album Backup & Restore.
add_library(mm_release STATIC
    src/release_metadata.cpp
    src/album_packager.cpp
    src/cloud_storage.cpp
    src/album_backup.cpp
)
target_include_directories(mm_release PUBLIC include)
target_link_libraries(mm_release PUBLIC
    mm_store
    mm_scan
    mm_albummodel
    mm_report
    mm_juce_gui_runtime
)
if(MSVC)
    target_compile_options(mm_release PRIVATE /W4 /utf-8)
else()
    target_compile_options(mm_release PRIVATE -Wall -Wextra -Wno-unused-parameter)
endif()
