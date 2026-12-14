// src/release — Album Packager (ZIP entire reviewed & tagged album for release).
#pragma once

#include <string>

#include "mm/albummodel/AlbumModel.h"
#include "mm/store/Store.h"
#include "mm/store/Thresholds.h"

namespace mm::release
{

struct ZipExportResult
{
    bool ok = false;
    std::string zipPath;
    int tracksExported = 0;
    std::string error;
};

// Packages the current album into an offline release ZIP containing:
//  - Tagged audio files in chosen album trackOrder (with cover art embedded)
//  - Album cover artwork + any track-specific cover artwork
//  - release_manifest.json (release metadata + mastering stats)
//  - spot_report.html (offline interactive review report)
ZipExportResult exportAlbumReleaseZip(store::Store& store,
                                      const albummodel::AlbumSnapshot& snap,
                                      const store::ThresholdConfig& thresholds,
                                      const std::string& outputZipPath);

} // namespace mm::release
