#pragma once

#include "fg/database.hpp"
#include "fg/types.hpp"

#include <optional>
#include <string>
#include <vector>

namespace fg {

class MediaRepository {
public:
    explicit MediaRepository(Database& db);

    // Library folders
    int64_t insertFolder(const LibraryFolder& folder);
    std::optional<LibraryFolder> getFolderById(int64_t id);
    std::optional<LibraryFolder> getFolderByPath(const std::string& canonicalPath);
    std::vector<LibraryFolder> listFolders(bool includeRemoved = false);
    void updateFolderIncludeSubfolders(int64_t folderId, bool include);
    void updateFolderEnabled(int64_t folderId, bool enabled);
    void updateFolderRemoved(int64_t folderId, bool removed);
    void updateFolderStatus(int64_t folderId, FolderStatus status);
    void updateFolderScanMeta(int64_t folderId, int64_t itemCount, int64_t lastScanAtMs);
    void refreshFolderItemCount(int64_t folderId);
    void deleteFolder(int64_t folderId);

    // Media items
    int64_t upsertMediaItem(const MediaItem& item);
    void upsertMediaBatch(const std::vector<MediaItem>& items);
    std::optional<MediaItem> getMediaById(int64_t id);
    std::optional<MediaItem> getMediaByPath(const std::string& canonicalPath);
    std::vector<MediaItem> listMediaForFolder(int64_t folderId);
    void deleteMediaByIds(const std::vector<int64_t>& ids);
    void deleteMediaByPath(const std::string& canonicalPath);
    void renameMediaPath(int64_t itemId,
                         const std::string& newPath,
                         const std::string& newParentDir,
                         const std::string& newName,
                         const std::string& newExt,
                         int64_t modifiedTimeNs);

    // Phase 2/3 metadata, thumbnail cache, favourites & resume position
    void updateThumbnailState(int64_t itemId,
                              const std::string& thumbPath,
                              int64_t thumbMtimeNs,
                              int64_t thumbSizeBytes,
                              int width,
                              int height,
                              int orientation,
                              int64_t durationMs,
                              bool decodeFailed);
    void invalidateAllThumbnails();
    void updateHashes(int64_t itemId,
                      const std::string& fastHash,
                      const std::string& sha256Hash,
                      uint64_t phash,
                      bool hasPhash);
    void setFavourite(int64_t itemId, bool fav);
    void updateResumePosition(int64_t itemId, int64_t posMs);

    // Gallery, Albums & Collections queries
    std::vector<MediaItem> queryGallery(const GalleryQueryOptions& opts);
    int64_t countGallery(const GalleryQueryOptions& opts);
    std::vector<AlbumEntry> listAlbums(const std::string& parentPath = "");
    CollectionSummary getCollectionSummary();
    IndexStats getStats();

    // Persistent Undo entries
    int64_t pushUndoAction(const std::string& actionType, const std::string& payloadJson, int64_t createdAtMs);
    std::optional<std::pair<int64_t, std::pair<std::string, std::string>>> peekLatestUndoAction(const std::string& actionTypeFilter = "");
    void deleteUndoAction(int64_t undoId);

    // Settings key/value
    void setSetting(const std::string& key, const std::string& value);
    std::optional<std::string> getSetting(const std::string& key);

private:
    Database& db_;
};

} // namespace fg
