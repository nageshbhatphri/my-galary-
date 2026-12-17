#include "fg/thumbnail_pipeline.hpp"
#include "fg/logger.hpp"

namespace fg {

ThumbnailPipeline::ThumbnailPipeline(MediaRepository& repo,
                                     ThumbnailCache& cache,
                                     ThreadPool& pool)
    : repo_(repo), cache_(cache), pool_(pool) {}

void ThumbnailPipeline::setFallbackDecoder(FallbackImageDecoder decoder) {
    fallbackDecoder_ = std::move(decoder);
}

void ThumbnailPipeline::setOnThumbnailReady(CompletionCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onReady_ = std::move(cb);
}

std::string ThumbnailPipeline::ensureThumbnailSync(int64_t mediaId, int targetSizePx) {
    auto itemOpt = repo_.getMediaById(mediaId);
    if (!itemOpt) return {};

    const MediaItem& item = *itemOpt;
    if (cache_.isCacheValid(item, targetSizePx)) {
        return item.thumbPath;
    }

    DecodedRgba decoded = MediaDecoder::decodeThumbnail(item.path, item.mediaType, targetSizePx);
    if (!decoded.ok && item.mediaType == MediaType::Image && fallbackDecoder_) {
        decoded = fallbackDecoder_(item.path, targetSizePx);
    }

    if (!decoded.ok || decoded.rgba.empty()) {
        repo_.updateThumbnailState(
            item.id, "", item.modifiedTimeNs, item.sizeBytes,
            decoded.sourceWidth, decoded.sourceHeight, decoded.orientation,
            decoded.durationMs, true);
        FG_LOG_WARN("thumbs", "Thumbnail decode failed (placeholder shown) for: " + item.path);
        return {};
    }

    const std::filesystem::path outPath = cache_.pathForItem(item.path, targetSizePx);
    if (!cache_.writeRgbaBmp(outPath, decoded.rgba.data(), decoded.width, decoded.height)) {
        return {};
    }

    const std::string thumbPathStr = outPath.generic_string();
    repo_.updateThumbnailState(
        item.id,
        thumbPathStr,
        item.modifiedTimeNs,
        item.sizeBytes,
        decoded.sourceWidth > 0 ? decoded.sourceWidth : decoded.width,
        decoded.sourceHeight > 0 ? decoded.sourceHeight : decoded.height,
        decoded.orientation,
        decoded.durationMs,
        false);

    return thumbPathStr;
}

void ThumbnailPipeline::requestThumbnailAsync(int64_t mediaId,
                                              int targetSizePx,
                                              TaskPriority priority) {
    {
        std::lock_guard<std::mutex> lock(inFlightMutex_);
        if (inFlightIds_.contains(mediaId)) {
            return;
        }
        inFlightIds_.insert(mediaId);
    }

    pool_.enqueue(priority, [this, mediaId, targetSizePx]() {
        std::string resultPath;
        try {
            resultPath = ensureThumbnailSync(mediaId, targetSizePx);
        } catch (const std::exception& ex) {
            FG_LOG_ERROR("thumbs", std::string("Exception generating thumb: ") + ex.what());
        } catch (...) {
            FG_LOG_ERROR("thumbs", "Unknown exception generating thumb");
        }

        {
            std::lock_guard<std::mutex> lock(inFlightMutex_);
            inFlightIds_.erase(mediaId);
        }

        CompletionCallback cb;
        {
            std::lock_guard<std::mutex> lock(cbMutex_);
            cb = onReady_;
        }
        if (cb) {
            cb(mediaId, !resultPath.empty(), resultPath);
        }
    });
}

void ThumbnailPipeline::rebuildAllThumbnails() {
    cache_.clearAll();
    repo_.invalidateAllThumbnails();
    FG_LOG_INFO("thumbs", "Invalidated all thumbnails for rebuild");
}

} // namespace fg
