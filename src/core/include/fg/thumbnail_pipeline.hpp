#pragma once

#include "fg/media_decoder.hpp"
#include "fg/media_repository.hpp"
#include "fg/thread_pool.hpp"
#include "fg/thumbnail_cache.hpp"

#include <atomic>
#include <filesystem>
#include <functional>
#include <mutex>
#include <unordered_set>

namespace fg {

class ThumbnailPipeline {
public:
    using FallbackImageDecoder = std::function<DecodedRgba(const std::filesystem::path&, int maxExtentPx)>;
    using CompletionCallback = std::function<void(int64_t mediaId, bool ok, const std::string& thumbPath)>;

    ThumbnailPipeline(MediaRepository& repo,
                      ThumbnailCache& cache,
                      ThreadPool& pool);

    void setFallbackDecoder(FallbackImageDecoder decoder);
    void setOnThumbnailReady(CompletionCallback cb);

    // Synchronous ensure/generate (returns cached path if valid, otherwise decodes & caches)
    std::string ensureThumbnailSync(int64_t mediaId, int targetSizePx = 320);

    // Asynchronous prioritized request (High for visible items, Low for background prewarm)
    void requestThumbnailAsync(int64_t mediaId,
                               int targetSizePx = 320,
                               TaskPriority priority = TaskPriority::High);

    void rebuildAllThumbnails();

private:
    MediaRepository& repo_;
    ThumbnailCache& cache_;
    ThreadPool& pool_;
    FallbackImageDecoder fallbackDecoder_;
    std::mutex cbMutex_;
    CompletionCallback onReady_;
    std::mutex inFlightMutex_;
    std::unordered_set<int64_t> inFlightIds_;
};

} // namespace fg
