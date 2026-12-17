#include "fg/services/thumbnail_image_provider.hpp"
#include "fg/media_decoder.hpp"

#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QPointer>
#include <QThreadPool>
#include <QUrl>
#include <QUrlQuery>

namespace fg::services {

namespace {

class AsyncThumbResponse final : public QQuickImageResponse {
public:
    AsyncThumbResponse(fg::ThumbnailPipeline& pipeline,
                       const QString& id,
                       const QSize& requestedSize) {
        QPointer<AsyncThumbResponse> self(this);
        QThreadPool::globalInstance()->start([self, &pipeline, id, requestedSize]() {
            if (!self) return;

            QImage img;
            QString err;
            const int targetPx = std::clamp(
                std::max(requestedSize.width(), requestedSize.height()) > 0
                    ? std::max(requestedSize.width(), requestedSize.height())
                    : 320,
                96,
                512);

            if (id.startsWith(QStringLiteral("item/"))) {
                const QString rest = id.mid(5);
                const int qPos = rest.indexOf(QLatin1Char('?'));
                const qint64 mediaId = rest.left(qPos >= 0 ? qPos : rest.size()).toLongLong();
                const std::string thumbPath = pipeline.ensureThumbnailSync(mediaId, targetPx);
                if (!thumbPath.empty()) {
                    img.load(QString::fromStdString(thumbPath));
                } else {
                    err = QStringLiteral("Thumbnail unavailable");
                }
            } else if (id.startsWith(QStringLiteral("frame"))) {
                const QUrl url(QStringLiteral("fg://") + id);
                const QUrlQuery q(url);
                const QString path = q.queryItemValue(QStringLiteral("path"), QUrl::FullyDecoded);
                const qint64 ms = q.queryItemValue(QStringLiteral("ms")).toLongLong();
                const auto frame = fg::MediaDecoder::extractVideoFrameAt(
                    std::filesystem::path(path.toStdString()), ms, 240);
                if (frame.ok && !frame.rgba.empty()) {
                    img = QImage(frame.rgba.data(), frame.width, frame.height,
                                 frame.width * 4, QImage::Format_RGBA8888).copy();
                } else {
                    err = QStringLiteral("Video frame preview unavailable");
                }
            }

            QMetaObject::invokeMethod(qApp, [self, img, err]() {
                if (!self) return;
                self->image_ = img;
                self->error_ = err;
                emit self->finished();
            }, Qt::QueuedConnection);
        });
    }

    QQuickTextureFactory* textureFactory() const override {
        if (image_.isNull()) return nullptr;
        return QQuickTextureFactory::textureFactoryForImage(image_);
    }

    QString errorString() const override { return error_; }

private:
    QImage image_;
    QString error_;
};

} // namespace

ThumbnailImageProvider::ThumbnailImageProvider(fg::ThumbnailPipeline& pipeline)
    : pipeline_(pipeline) {}

QQuickImageResponse* ThumbnailImageProvider::requestImageResponse(const QString& id,
                                                                  const QSize& requestedSize) {
    return new AsyncThumbResponse(pipeline_, id, requestedSize);
}

fg::DecodedRgba ThumbnailImageProvider::decodeWithQtFallback(const std::filesystem::path& path,
                                                             int maxExtentPx) {
    fg::DecodedRgba out;
    QImageReader reader(QString::fromStdString(path.string()));
    reader.setAutoTransform(true); // Respects EXIF rotation
    const QSize orig = reader.size();
    if (orig.isValid()) {
        out.sourceWidth = orig.width();
        out.sourceHeight = orig.height();
        if (orig.width() > fg::MediaDecoder::kMaxSafeDimension ||
            orig.height() > fg::MediaDecoder::kMaxSafeDimension) {
            out.error = "Image dimensions exceed safety limit";
            return out;
        }
        if (maxExtentPx > 0 && (orig.width() > maxExtentPx || orig.height() > maxExtentPx)) {
            QSize scaled = orig;
            scaled.scale(maxExtentPx, maxExtentPx, Qt::KeepAspectRatio);
            reader.setScaledSize(scaled);
        }
    }

    QImage img = reader.read();
    if (img.isNull()) {
        out.error = reader.errorString().toStdString();
        return out;
    }

    if (out.sourceWidth == 0) out.sourceWidth = img.width();
    if (out.sourceHeight == 0) out.sourceHeight = img.height();

    if (maxExtentPx > 0 && (img.width() > maxExtentPx || img.height() > maxExtentPx)) {
        img = img.scaled(maxExtentPx, maxExtentPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }

    img = img.convertToFormat(QImage::Format_RGBA8888);
    out.ok = true;
    out.width = img.width();
    out.height = img.height();
    out.rgba.resize(static_cast<size_t>(img.width()) * img.height() * 4);
    for (int y = 0; y < img.height(); ++y) {
        std::memcpy(out.rgba.data() + static_cast<size_t>(y) * img.width() * 4,
                    img.constScanLine(y),
                    static_cast<size_t>(img.width()) * 4);
    }
    return out;
}

} // namespace fg::services
