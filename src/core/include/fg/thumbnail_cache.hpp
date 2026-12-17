#pragma once

#include "fg/media_repository.hpp"
#include "fg/thread_pool.hpp"
#include "fg/types.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_set>

namespace fg {

class ThumbnailCache {
public:
    explicit ThumbnailCache(std::filesystem::path cacheDir,
                            int64_t maxBytes = 512LL * 1024 * 1024);

    void setCacheDir(const std::filesystem::path& dir);
    std::filesystem::path cacheDir() const { return cacheDir_; }

    void setMaxBytes(int64_t maxBytes);
    int64_t maxBytes() const { return maxBytes_; }

    // Deterministic sharded path inside cacheDir for a media path + target tile size
    std::filesystem::path pathForItem(const std::string& canonicalMediaPath, int targetSizePx) const;

    // True only if cached thumbnail file exists AND size/mtime match the indexed item
    bool isCacheValid(const MediaItem& item, int targetSizePx) const;

    // Writes/reads 32-bit BGRA/RGBA thumbnail buffer (or delegates to encoded image bytes)
    bool writeRgbaBmp(const std::filesystem::path& outPath, const uint8_t* rgba, int width, int height) const;

    // Removes oldest thumbnails when cache exceeds maxBytes_
    int64_t enforceSizeLimit();

    // Clears all cached thumbnails from disk
    void clearAll();
    int64_t currentSizeBytes() const;

private:
    std::filesystem::path cacheDir_;
    int64_t maxBytes_;
    mutable std::mutex mutex_;
};

} // namespace fg
