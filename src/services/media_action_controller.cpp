#include "fg/services/media_action_controller.hpp"
#include "fg/media_decoder.hpp"
#include "fg/metadata_extractor.hpp"
#include "fg/thumbnail_cache.hpp"

#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QImage>
#include <QProcess>
#include <QUrl>
#include <filesystem>

namespace fg::services {

MediaActionController::MediaActionController(fg::MediaRepository& repo, QObject* parent)
    : QObject(parent), repo_(repo) {}

void MediaActionController::toggleFavourite(qint64 mediaId) {
    if (auto item = repo_.getMediaById(mediaId)) {
        repo_.setFavourite(mediaId, !item->favourite);
        emit itemUpdated(mediaId);
    }
}

void MediaActionController::saveResumePosition(qint64 mediaId, qint64 posMs) {
    repo_.updateResumePosition(mediaId, posMs);
    emit itemUpdated(mediaId);
}

QVariantMap MediaActionController::inspectExif(qint64 mediaId) const {
    QVariantMap m;
    auto item = repo_.getMediaById(mediaId);
    if (!item) return m;

    const auto exif = fg::MetadataExtractor::extractImageMetadata(item->path);
    m.insert(QStringLiteral("name"), QString::fromStdString(item->name));
    m.insert(QStringLiteral("path"), QString::fromStdString(item->path));
    m.insert(QStringLiteral("sizeBytes"), static_cast<qint64>(item->sizeBytes));
    m.insert(QStringLiteral("width"), exif.width > 0 ? exif.width : item->width);
    m.insert(QStringLiteral("height"), exif.height > 0 ? exif.height : item->height);
    const qint64 dtMs = exif.dateTakenMs > 0 ? exif.dateTakenMs : item->dateTakenMs;
    m.insert(QStringLiteral("dateText"),
             dtMs > 0 ? QDateTime::fromMSecsSinceEpoch(dtMs).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                      : QStringLiteral("Unknown"));
    m.insert(QStringLiteral("cameraMake"), QString::fromStdString(exif.cameraMake));
    m.insert(QStringLiteral("cameraModel"), QString::fromStdString(exif.cameraModel));
    m.insert(QStringLiteral("lensModel"), QString::fromStdString(exif.lensModel));
    m.insert(QStringLiteral("iso"), exif.iso);
    m.insert(QStringLiteral("aperture"), exif.apertureFNumber);
    m.insert(QStringLiteral("exposure"), exif.exposureSeconds);
    m.insert(QStringLiteral("focalLength"), exif.focalLengthMm);
    if (exif.gpsLat.has_value() && exif.gpsLon.has_value()) {
        m.insert(QStringLiteral("gps"),
                 QStringLiteral("%1, %2").arg(*exif.gpsLat, 0, 'f', 5).arg(*exif.gpsLon, 0, 'f', 5));
    } else if (item->gpsLat.has_value() && item->gpsLon.has_value()) {
        m.insert(QStringLiteral("gps"),
                 QStringLiteral("%1, %2").arg(*item->gpsLat, 0, 'f', 5).arg(*item->gpsLon, 0, 'f', 5));
    } else {
        m.insert(QStringLiteral("gps"), QString());
    }
    return m;
}

void MediaActionController::openWithDefaultApp(const QString& path) const {
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void MediaActionController::openInExplorer(const QString& path) const {
#if defined(_WIN32)
    QProcess::startDetached(QStringLiteral("explorer.exe"),
                            {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
#else
    const std::filesystem::path p(path.toStdString());
    QDesktopServices::openUrl(QUrl::fromLocalFile(QString::fromStdString(p.parent_path().string())));
#endif
}

QString MediaActionController::saveVideoFrameAsPhoto(const QString& videoPath, qint64 positionMs) const {
    const std::filesystem::path src(videoPath.toStdString());
    const auto frame = fg::MediaDecoder::extractVideoFrameAt(src, positionMs, 0);
    if (!frame.ok || frame.rgba.empty()) {
        emit const_cast<MediaActionController*>(this)->statusMessage(
            QStringLiteral("Could not extract video frame."));
        return {};
    }

    const std::filesystem::path outPath =
        src.parent_path() / (src.stem().string() + "_frame_" + std::to_string(positionMs) + ".png");
    const QImage img(frame.rgba.data(), frame.width, frame.height,
                     frame.width * 4, QImage::Format_RGBA8888);
    if (img.save(QString::fromStdString(outPath.string()), "PNG")) {
        const QString saved = QString::fromStdString(outPath.string());
        emit const_cast<MediaActionController*>(this)->statusMessage(
            QStringLiteral("Saved frame as copy: ") + saved);
        return saved;
    }
    return {};
}

} // namespace fg::services
