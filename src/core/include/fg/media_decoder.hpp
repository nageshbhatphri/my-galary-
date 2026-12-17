#pragma once

#include "fg/types.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fg {

struct DecodedRgba {
    bool ok = false;
    int width = 0;
    int height = 0;
    int sourceWidth = 0;
    int sourceHeight = 0;
    int orientation = 1;
    int64_t durationMs = 0;
    std::vector<uint8_t> rgba; // 4 bytes per pixel
    std::string error;
};

class MediaDecoder {
public:
    // Applies EXIF orientation (1..8) to an RGBA buffer in-place/copy
    static DecodedRgba applyExifOrientation(const uint8_t* rgba, int width, int height, int orientation);

    // High-quality bilinear downsampler preserving alpha
    static DecodedRgba resizeRgbaToMaxExtent(const uint8_t* rgba, int width, int height, int maxExtentPx);

    // Returns average luma [0..255] to skip black fade-in video frames
    static double averageLumaRgba(const uint8_t* rgba, int width, int height);

    // Decodes image or extracts a non-black video frame thumbnail safely (never throws/crashes)
    static DecodedRgba decodeThumbnail(const std::filesystem::path& path,
                                       MediaType type,
                                       int maxExtentPx = 320);

    // Extracts a single video frame at positionMs into RGBA (FFmpeg-backed on Windows)
    static DecodedRgba extractVideoFrameAt(const std::filesystem::path& path,
                                             int64_t positionMs,
                                             int maxExtentPx = 0);

    static constexpr int kMaxSafeDimension = 32768;
};

} // namespace fg
