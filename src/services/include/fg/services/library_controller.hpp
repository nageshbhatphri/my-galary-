#pragma once

#include "fg/database.hpp"
#include "fg/indexer.hpp"
#include "fg/library_manager.hpp"
#include "fg/media_repository.hpp"
#include "fg/services/album_list_model.hpp"
#include "fg/services/folder_list_model.hpp"
#include "fg/services/gallery_list_model.hpp"
#include "fg/services/media_action_controller.hpp"
#include "fg/services/settings_controller.hpp"
#include "fg/thread_pool.hpp"
#include "fg/thumbnail_cache.hpp"
#include "fg/thumbnail_pipeline.hpp"

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariantMap>

namespace fg::services {

class LibraryController : public QObject {
    Q_OBJECT
    Q_PROPERTY(FolderListModel* foldersModel READ foldersModel CONSTANT)
    Q_PROPERTY(GalleryListModel* galleryModel READ galleryModel CONSTANT)
    Q_PROPERTY(AlbumListModel* albumsModel READ albumsModel CONSTANT)
    Q_PROPERTY(SettingsController* settings READ settings CONSTANT)
    Q_PROPERTY(MediaActionController* mediaActions READ mediaActions CONSTANT)
    Q_PROPERTY(bool isEmpty READ isEmpty NOTIFY libraryChanged)
    Q_PROPERTY(bool canUndoRemove READ canUndoRemove NOTIFY libraryChanged)
    Q_PROPERTY(bool isScanning READ isScanning NOTIFY scanningChanged)
    Q_PROPERTY(QString lastBannerMessage READ lastBannerMessage NOTIFY bannerChanged)
    Q_PROPERTY(QString pendingMergePath READ pendingMergePath NOTIFY overlapPromptRequested)
    Q_PROPERTY(QString pendingMergeMessage READ pendingMergeMessage NOTIFY overlapPromptRequested)
    Q_PROPERTY(QVariantMap collectionCounts READ collectionCounts NOTIFY libraryChanged)
    Q_PROPERTY(QString activeFilterLabel READ activeFilterLabel NOTIFY filterChanged)
    Q_PROPERTY(int sortOrder READ sortOrder NOTIFY filterChanged)
    Q_PROPERTY(int typeFilter READ typeFilter NOTIFY filterChanged)

public:
    explicit LibraryController(const QString& dataDir, QObject* parent = nullptr);
    ~LibraryController() override;

    FolderListModel* foldersModel() { return &foldersModel_; }
    GalleryListModel* galleryModel() { return &galleryModel_; }
    AlbumListModel* albumsModel() { return &albumsModel_; }
    SettingsController* settings() { return &settings_; }
    MediaActionController* mediaActions() { return &mediaActions_; }
    fg::ThumbnailPipeline& thumbnailPipeline() { return thumbPipeline_; }

    bool isEmpty() const;
    bool canUndoRemove() const;
    bool isScanning() const;
    QString lastBannerMessage() const { return lastBannerMessage_; }
    QString pendingMergePath() const { return pendingMergePath_; }
    QString pendingMergeMessage() const { return pendingMergeMessage_; }
    QVariantMap collectionCounts() const;
    QString activeFilterLabel() const { return activeFilterLabel_; }
    int sortOrder() const { return static_cast<int>(currentQuery_.sortOrder); }
    int typeFilter() const { return typeFilter_; }

    Q_INVOKABLE void initializeInstantStartup();
    Q_INVOKABLE void addFolderUrl(const QUrl& folderUrl);
    Q_INVOKABLE void addFolderUrls(const QList<QUrl>& folderUrls);
    Q_INVOKABLE void confirmPendingMerge();
    Q_INVOKABLE void dismissPendingMerge();
    Q_INVOKABLE void setIncludeSubfolders(qint64 folderId, bool include);
    Q_INVOKABLE void setFolderEnabled(qint64 folderId, bool enabled);
    Q_INVOKABLE void rescanFolder(qint64 folderId);
    Q_INVOKABLE void removeFolder(qint64 folderId);
    Q_INVOKABLE void undoLastRemoveFolder();
    Q_INVOKABLE void refreshFolderStatuses();

    // Phase 2 search, sort, album & collection filters
    Q_INVOKABLE void setSearchText(const QString& text);
    Q_INVOKABLE void setSortOrder(int order);
    Q_INVOKABLE void setTypeFilter(int filter); // 0=All, 1=Photos, 2=Videos, 3=Favourites
    Q_INVOKABLE void clearGalleryFilter();
    Q_INVOKABLE void openAlbumItems(const QString& albumId,
                                      const QString& title,
                                      const QString& path,
                                      qint64 folderId,
                                      bool isSystem);
    Q_INVOKABLE void openCollection(const QString& collectionKey);

signals:
    void libraryChanged();
    void scanningChanged();
    void bannerChanged();
    void overlapPromptRequested();
    void filterChanged();
    void navigateToPicturesRequested();

private:
    void reloadModels();
    void setBanner(const QString& msg);

    fg::Database db_;
    fg::MediaRepository repo_;
    fg::ThreadPool pool_;
    fg::ThumbnailCache thumbCache_;
    fg::ThumbnailPipeline thumbPipeline_;
    fg::LibraryManager libraryManager_;
    fg::Indexer indexer_;
    FolderListModel foldersModel_;
    GalleryListModel galleryModel_;
    AlbumListModel albumsModel_;
    SettingsController settings_;
    MediaActionController mediaActions_;
    fg::GalleryQueryOptions currentQuery_;
    QString activeFilterLabel_;
    int typeFilter_ = 0;
    QString lastBannerMessage_;
    QString pendingMergePath_;
    QString pendingMergeMessage_;
};

} // namespace fg::services
