#pragma once

#include "fg/media_repository.hpp"

#include <QObject>
#include <QVariantMap>

namespace fg::services {

class MediaActionController : public QObject {
    Q_OBJECT

public:
    explicit MediaActionController(fg::MediaRepository& repo, QObject* parent = nullptr);

    Q_INVOKABLE void toggleFavourite(qint64 mediaId);
    Q_INVOKABLE void saveResumePosition(qint64 mediaId, qint64 posMs);
    Q_INVOKABLE QVariantMap inspectExif(qint64 mediaId) const;
    Q_INVOKABLE void openWithDefaultApp(const QString& path) const;
    Q_INVOKABLE void openInExplorer(const QString& path) const;
    Q_INVOKABLE QString saveVideoFrameAsPhoto(const QString& videoPath, qint64 positionMs) const;

signals:
    void itemUpdated(qint64 mediaId);
    void statusMessage(const QString& message);

private:
    fg::MediaRepository& repo_;
};

} // namespace fg::services
