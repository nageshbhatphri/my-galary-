#include "fg/services/library_controller.hpp"
#include "fg/services/thumbnail_image_provider.hpp"
#include "fg/logger.hpp"
#include "fg/platform.hpp"

#include <QMetaObject>
#include <filesystem>

namespace fg::services {

LibraryController::LibraryController(const QString& dataDir, QObject* parent)
    : QObject(parent),
      repo_(db_),
      pool_(0),
      thumbCache_(std::filesystem::path(dataDir.toStdString()) / "thumbs"),
      thumbPipeline_(repo_, thumbCache_, pool_),
      libraryManager_(repo_),
      indexer_(repo_, libraryManager_, pool_),
      foldersModel_(this),
      galleryModel_(repo_, this),
      albumsModel_(repo_, this),
      settings_(repo_, thumbCache_, thumbPipeline_, this),
      mediaActions_(repo_, this) {
    const std::filesystem::path baseDir(dataDir.toStdString());
    fg::Logger::instance().configure(baseDir / "logs" / "folder_gallery.log", fg::LogLevel::Info);
    fg::installPlatformCrashHandler(baseDir / "logs");
    db_.open(baseDir / "folder_gallery.db");

    thumbPipeline_.setFallbackDecoder(&ThumbnailImageProvider::decodeWithQtFallback);

    indexer_.setOnIndexChanged([this]() {
        QMetaObject::invokeMethod(this, [this]() {
            reloadModels();
            emit scanningChanged();
        }, Qt::QueuedConnection);
    });

    connect(&settings_, &SettingsController::thumbnailsRebuilt, this, [this]() {
        galleryModel_.reload();
        albumsModel_.reload();
    });

    connect(&mediaActions_, &MediaActionController::itemUpdated, this, [this](qint64 mediaId) {
        galleryModel_.refreshItemById(mediaId);
        albumsModel_.reload();
        emit libraryChanged();
    });
}

LibraryController::~LibraryController() {
    indexer_.stopWatching();
    pool_.shutdown();
    db_.close();
}

bool LibraryController::isEmpty() const {
    return libraryManager_.isEmpty();
}

bool LibraryController::canUndoRemove() const {
    return libraryManager_.hasUndoableRemoveFolder();
}

bool LibraryController::isScanning() const {
    return indexer_.isScanning();
}

QVariantMap LibraryController::collectionCounts() const {
    const auto sum = const_cast<fg::MediaRepository&>(repo_).getCollectionSummary();
    QVariantMap m;
    m.insert(QStringLiteral("videos"), static_cast<qint64>(sum.videosCount));
    m.insert(QStringLiteral("screenshots"), static_cast<qint64>(sum.screenshotsCount));
    m.insert(QStringLiteral("documents"), static_cast<qint64>(sum.documentsCount));
    m.insert(QStringLiteral("locations"), static_cast<qint64>(sum.locationsCount));
    m.insert(QStringLiteral("music"), static_cast<qint64>(sum.musicCount));
    m.insert(QStringLiteral("favourites"), static_cast<qint64>(sum.favouritesCount));
    m.insert(QStringLiteral("recent"), static_cast<qint64>(sum.recentCount));
    return m;
}

void LibraryController::initializeInstantStartup() {
    indexer_.hydrateInstantStartup();
    reloadModels();
    indexer_.reconcileAllAsync();
    emit scanningChanged();
}

void LibraryController::addFolderUrl(const QUrl& folderUrl) {
    const QString localPath = folderUrl.toLocalFile();
    if (localPath.isEmpty()) return;

    const auto res = libraryManager_.addFolder(localPath.toStdString(), true);
    if (res.added) {
        reloadModels();
        indexer_.fullScanFolderAsync(res.folderId);
        emit scanningChanged();
        setBanner(QStringLiteral("Added folder and started background indexing."));
        return;
    }

    if (res.overlap.kind == fg::OverlapKind::ChildOfExisting ||
        res.overlap.kind == fg::OverlapKind::ParentOfExisting) {
        pendingMergePath_ = localPath;
        pendingMergeMessage_ = QString::fromStdString(res.overlap.message);
        emit overlapPromptRequested();
    } else if (!res.errorMessage.empty()) {
        setBanner(QString::fromStdString(res.errorMessage));
    }
}

void LibraryController::addFolderUrls(const QList<QUrl>& folderUrls) {
    std::vector<std::string> paths;
    paths.reserve(static_cast<size_t>(folderUrls.size()));
    for (const auto& url : folderUrls) {
        if (!url.toLocalFile().isEmpty()) {
            paths.push_back(url.toLocalFile().toStdString());
        }
    }
    const auto results = libraryManager_.addMultipleFolders(paths, true);
    int addedCount = 0;
    for (const auto& r : results) {
        if (r.added) {
            ++addedCount;
            indexer_.fullScanFolderAsync(r.folderId);
        }
    }
    reloadModels();
    emit scanningChanged();
    setBanner(QStringLiteral("Added %1 folder(s).").arg(addedCount));
}

void LibraryController::confirmPendingMerge() {
    if (pendingMergePath_.isEmpty()) return;
    const auto res = libraryManager_.addFolderWithMerge(pendingMergePath_.toStdString(), true);
    pendingMergePath_.clear();
    pendingMergeMessage_.clear();
    if (res.added) {
        reloadModels();
        indexer_.fullScanFolderAsync(res.folderId);
        emit scanningChanged();
        setBanner(QStringLiteral("Merged overlapping library folders."));
    }
}

void LibraryController::dismissPendingMerge() {
    pendingMergePath_.clear();
    pendingMergeMessage_.clear();
}

void LibraryController::setIncludeSubfolders(qint64 folderId, bool include) {
    if (libraryManager_.setIncludeSubfolders(folderId, include)) {
        reloadModels();
        if (include) indexer_.reconcileFolderAsync(folderId);
        indexer_.syncWatchers();
    }
}

void LibraryController::setFolderEnabled(qint64 folderId, bool enabled) {
    if (libraryManager_.setEnabled(folderId, enabled)) {
        reloadModels();
        indexer_.syncWatchers();
        if (enabled) indexer_.reconcileFolderAsync(folderId);
    }
}

void LibraryController::rescanFolder(qint64 folderId) {
    indexer_.fullScanFolderAsync(folderId);
    emit scanningChanged();
}

void LibraryController::removeFolder(qint64 folderId) {
    if (libraryManager_.removeFolder(folderId)) {
        indexer_.syncWatchers();
        reloadModels();
        setBanner(QStringLiteral("Removed folder from gallery (files on disk untouched)."));
    }
}

void LibraryController::undoLastRemoveFolder() {
    if (auto restored = libraryManager_.undoLastRemoveFolder()) {
        reloadModels();
        indexer_.reconcileFolderAsync(restored->id);
        indexer_.syncWatchers();
        setBanner(QStringLiteral("Restored folder: %1").arg(QString::fromStdString(restored->name)));
    }
}

void LibraryController::refreshFolderStatuses() {
    libraryManager_.refreshAllStatuses();
    reloadModels();
}

void LibraryController::setSearchText(const QString& text) {
    currentQuery_.searchText = text.toStdString();
    galleryModel_.setQueryOptions(currentQuery_);
}

void LibraryController::setSortOrder(int order) {
    currentQuery_.sortOrder = static_cast<fg::SortOrder>(order);
    galleryModel_.setQueryOptions(currentQuery_);
    emit filterChanged();
}

void LibraryController::setTypeFilter(int filter) {
    typeFilter_ = filter;
    currentQuery_.includeImages = (filter == 0 || filter == 1 || filter == 3);
    currentQuery_.includeVideos = (filter == 0 || filter == 2 || filter == 3);
    currentQuery_.favouritesOnly = (filter == 3);
    galleryModel_.setQueryOptions(currentQuery_);
    emit filterChanged();
}

void LibraryController::clearGalleryFilter() {
    const fg::SortOrder keepSort = currentQuery_.sortOrder;
    const std::string keepSearch = currentQuery_.searchText;
    currentQuery_ = fg::GalleryQueryOptions{};
    currentQuery_.sortOrder = keepSort;
    currentQuery_.searchText = keepSearch;
    typeFilter_ = 0;
    activeFilterLabel_.clear();
    galleryModel_.setQueryOptions(currentQuery_);
    emit filterChanged();
}

void LibraryController::openAlbumItems(const QString& albumId,
                                       const QString& title,
                                       const QString& path,
                                       qint64 folderId,
                                       bool isSystem) {
    clearGalleryFilter();
    if (isSystem) {
        if (albumId == QStringLiteral("sys:recent")) {
            currentQuery_.recentOnly = true;
        } else if (albumId == QStringLiteral("sys:favourites")) {
            currentQuery_.favouritesOnly = true;
        }
    } else if (!path.isEmpty()) {
        currentQuery_.folderId = folderId;
        currentQuery_.parentDirExact = path.toStdString();
    }
    activeFilterLabel_ = title;
    galleryModel_.setQueryOptions(currentQuery_);
    emit filterChanged();
    emit navigateToPicturesRequested();
}

void LibraryController::openCollection(const QString& collectionKey) {
    clearGalleryFilter();
    if (collectionKey == QStringLiteral("videos")) {
        currentQuery_.includeImages = false;
        currentQuery_.includeVideos = true;
        activeFilterLabel_ = QStringLiteral("Videos");
    } else if (collectionKey == QStringLiteral("screenshots")) {
        currentQuery_.screenshotsOnly = true;
        currentQuery_.includeVideos = false;
        activeFilterLabel_ = QStringLiteral("Screenshots");
    } else if (collectionKey == QStringLiteral("locations")) {
        currentQuery_.locationsOnly = true;
        activeFilterLabel_ = QStringLiteral("Locations");
    } else if (collectionKey == QStringLiteral("favourites")) {
        currentQuery_.favouritesOnly = true;
        activeFilterLabel_ = QStringLiteral("Favourites");
    } else if (collectionKey == QStringLiteral("recent")) {
        currentQuery_.recentOnly = true;
        activeFilterLabel_ = QStringLiteral("Recent");
    } else if (collectionKey == QStringLiteral("music")) {
        currentQuery_.includeImages = false;
        currentQuery_.includeVideos = false;
        currentQuery_.includeAudio = true;
        activeFilterLabel_ = QStringLiteral("Music (Audio Index)");
    }
    galleryModel_.setQueryOptions(currentQuery_);
    emit filterChanged();
    emit navigateToPicturesRequested();
}

void LibraryController::reloadModels() {
    foldersModel_.setFolders(libraryManager_.listFolders(false));
    galleryModel_.setQueryOptions(currentQuery_);
    albumsModel_.reload();
    emit libraryChanged();
}

void LibraryController::setBanner(const QString& msg) {
    lastBannerMessage_ = msg;
    emit bannerChanged();
}

} // namespace fg::services
