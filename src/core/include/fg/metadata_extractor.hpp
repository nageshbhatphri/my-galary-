#pragma once

#include "fg/types.hpp"

#include <cstdint>
#include <filesystem>
#include <vector>

namespace fg {

class MetadataExtractor {
public:
    // Extracts dimensions, EXIF orientation (1..8), date taken, GPS, and camera info
    // Never throws or crashes on truncated/corrupt files.
    static ExifDetails extractImageMetadata(const std::filesystem::path& path);

    // Parses an EXIF datetime string ("YYYY:MM:DD HH:MM:SS") to epoch ms
    static int64_t parseExifDateTimeMs(const std::string& dt);
};

} // namespace fg
