#pragma once

#include "fg/thumbnail_pipeline.hpp"

#include <QQuickAsyncImageProvider>

namespace fg::services {

class ThumbnailImageProvider : public QQuickAsyncImageProvider {
public:
    explicit ThumbnailImageProvider(fg::ThumbnailPipeline& pipeline);

    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

    // Qt QImageReader + QSvgRenderer fallback injected into Core ThumbnailPipeline
    static fg::DecodedRgba decodeWithQtFallback(const std::filesystem::path& path, int maxExtentPx);

private:
    fg::ThumbnailPipeline& pipeline_;
};

} // namespace fg::services
