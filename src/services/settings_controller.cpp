#include "fg/services/settings_controller.hpp"

#include <QGuiApplication>
#include <QStyleHints>
#include <algorithm>

namespace fg::services {

SettingsController::SettingsController(fg::MediaRepository& repo,
                                       fg::ThumbnailCache& cache,
                                       fg::ThumbnailPipeline& pipeline,
                                       QObject* parent)
    : QObject(parent), repo_(repo), cache_(cache), pipeline_(pipeline) {
    if (auto v = repo_.getSetting("theme_mode")) themeMode_ = QString::fromStdString(*v);
    if (auto v = repo_.getSetting("thumbnail_size")) thumbnailSize_ = std::clamp(std::stoi(*v), 96, 320);
    if (auto v = repo_.getSetting("cache_limit_mb")) {
        cacheLimitMb_ = std::clamp(std::stoi(*v), 64, 16384);
        cache_.setMaxBytes(static_cast<int64_t>(cacheLimitMb_) * 1024LL * 1024LL);
    }
    if (auto v = repo_.getSetting("video_volume")) videoVolume_ = std::clamp(std::stod(*v), 0.0, 1.0);
    if (auto v = repo_.getSetting("video_muted")) videoMuted_ = (*v == "1");

    if (auto* hints = QGuiApplication::styleHints()) {
        connect(hints, &QStyleHints::colorSchemeChanged, this, &SettingsController::settingsChanged);
    }
}

void SettingsController::setThemeMode(const QString& mode) {
    if (themeMode_ == mode) return;
    themeMode_ = mode;
    repo_.setSetting("theme_mode", mode.toStdString());
    emit settingsChanged();
}

bool SettingsController::darkMode() const {
    if (themeMode_ == QStringLiteral("dark")) return true;
    if (themeMode_ == QStringLiteral("light")) return false;
    if (auto* hints = QGuiApplication::styleHints()) {
        return hints->colorScheme() == Qt::ColorScheme::Dark;
    }
    return false;
}

void SettingsController::setThumbnailSize(int px) {
    const int clamped = std::clamp(px, 96, 320);
    if (thumbnailSize_ == clamped) return;
    thumbnailSize_ = clamped;
    repo_.setSetting("thumbnail_size", std::to_string(clamped));
    emit settingsChanged();
}

void SettingsController::adjustThumbnailSize(int delta) {
    setThumbnailSize(thumbnailSize_ + delta);
}

void SettingsController::setCacheLimitMb(int mb) {
    const int clamped = std::clamp(mb, 64, 16384);
    if (cacheLimitMb_ == clamped) return;
    cacheLimitMb_ = clamped;
    repo_.setSetting("cache_limit_mb", std::to_string(clamped));
    cache_.setMaxBytes(static_cast<int64_t>(clamped) * 1024LL * 1024LL);
    cache_.enforceSizeLimit();
    emit settingsChanged();
    emit cacheStatsChanged();
}

double SettingsController::cacheUsageMb() const {
    return static_cast<double>(cache_.currentSizeBytes()) / (1024.0 * 1024.0);
}

void SettingsController::setVideoVolume(double vol) {
    const double clamped = std::clamp(vol, 0.0, 1.0);
    if (qFuzzyCompare(videoVolume_, clamped)) return;
    videoVolume_ = clamped;
    repo_.setSetting("video_volume", std::to_string(clamped));
    emit settingsChanged();
}

void SettingsController::setVideoMuted(bool muted) {
    if (videoMuted_ == muted) return;
    videoMuted_ = muted;
    repo_.setSetting("video_muted", muted ? "1" : "0");
    emit settingsChanged();
}

void SettingsController::rebuildThumbnails() {
    pipeline_.rebuildAllThumbnails();
    emit cacheStatsChanged();
    emit thumbnailsRebuilt();
}

} // namespace fg::services
