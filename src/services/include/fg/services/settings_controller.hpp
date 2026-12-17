#pragma once

#include "fg/media_repository.hpp"
#include "fg/thumbnail_cache.hpp"
#include "fg/thumbnail_pipeline.hpp"

#include <QObject>
#include <QString>

namespace fg::services {

class SettingsController : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString themeMode READ themeMode WRITE setThemeMode NOTIFY settingsChanged)
    Q_PROPERTY(bool darkMode READ darkMode NOTIFY settingsChanged)
    Q_PROPERTY(int thumbnailSize READ thumbnailSize WRITE setThumbnailSize NOTIFY settingsChanged)
    Q_PROPERTY(int cacheLimitMb READ cacheLimitMb WRITE setCacheLimitMb NOTIFY settingsChanged)
    Q_PROPERTY(double cacheUsageMb READ cacheUsageMb NOTIFY cacheStatsChanged)
    Q_PROPERTY(double videoVolume READ videoVolume WRITE setVideoVolume NOTIFY settingsChanged)
    Q_PROPERTY(bool videoMuted READ videoMuted WRITE setVideoMuted NOTIFY settingsChanged)

public:
    SettingsController(fg::MediaRepository& repo,
                       fg::ThumbnailCache& cache,
                       fg::ThumbnailPipeline& pipeline,
                       QObject* parent = nullptr);

    QString themeMode() const { return themeMode_; }
    void setThemeMode(const QString& mode);

    bool darkMode() const;

    int thumbnailSize() const { return thumbnailSize_; }
    void setThumbnailSize(int px);

    int cacheLimitMb() const { return cacheLimitMb_; }
    void setCacheLimitMb(int mb);

    double cacheUsageMb() const;

    double videoVolume() const { return videoVolume_; }
    void setVideoVolume(double vol);

    bool videoMuted() const { return videoMuted_; }
    void setVideoMuted(bool muted);

    Q_INVOKABLE void adjustThumbnailSize(int delta);
    Q_INVOKABLE void rebuildThumbnails();

signals:
    void settingsChanged();
    void cacheStatsChanged();
    void thumbnailsRebuilt();

private:
    fg::MediaRepository& repo_;
    fg::ThumbnailCache& cache_;
    fg::ThumbnailPipeline& pipeline_;
    QString themeMode_ = QStringLiteral("system");
    int thumbnailSize_ = 168;
    int cacheLimitMb_ = 512;
    double videoVolume_ = 0.85;
    bool videoMuted_ = false;
};

} // namespace fg::services
