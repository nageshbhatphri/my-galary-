#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fg {

enum class MediaType : int {
    Unknown = 0,
    Image = 1,
    Video = 2,
    Audio = 3
};

enum class FolderStatus : int {
    Ok = 0,
    Offline = 1,
    Missing = 2
};

enum class OverlapKind : int {
    None = 0,
    Duplicate = 1,
    ChildOfExisting = 2,
    ParentOfExisting = 3
};

enum class SortOrder : int {
    DateDesc = 0,
    DateAsc = 1,
    NameAsc = 2,
    SizeDesc = 3
};

struct LibraryFolder {
    int64_t id = 0;
    std::string name;
    std::string path;
    bool includeSubfolders = true;
    bool enabled = true;
    bool removedFromGallery = false;
    FolderStatus status = FolderStatus::Ok;
    int64_t itemCount = 0;
    int64_t lastScanAtMs = 0;
    int64_t createdAtMs = 0;
};

struct MediaItem {
    int64_t id = 0;
    int64_t folderId = 0;
    std::string path;
    std::string parentDir;
    std::string name;
    std::string ext;
    MediaType mediaType = MediaType::Unknown;
    int64_t sizeBytes = 0;
    int64_t modifiedTimeNs = 0;
    int64_t dateTakenMs = 0;
    int64_t durationMs = 0;
    int width = 0;
    int height = 0;
    int orientation = 1; // EXIF 1..8
    std::optional<double> gpsLat;
    std::optional<double> gpsLon;
    std::string locationName;
    std::string thumbPath;
    int64_t thumbMtimeNs = 0;
    int64_t thumbSizeBytes = 0;
    int rating = 0;
    bool favourite = false;
    std::string fastHash;
    std::string sha256Hash;
    uint64_t phash = 0;
    bool hasPhash = false;
    int64_t burstGroupId = 0;
    bool isLocked = false;
    int64_t deletedAtMs = 0;
    int64_t indexedAtMs = 0;
    int64_t resumePosMs = 0;
    bool decodeFailed = false;
};

struct ExifDetails {
    int width = 0;
    int height = 0;
    int orientation = 1;
    int64_t dateTakenMs = 0;
    std::optional<double> gpsLat;
    std::optional<double> gpsLon;
    std::string cameraMake;
    std::string cameraModel;
    std::string lensModel;
    double apertureFNumber = 0.0;
    double exposureSeconds = 0.0;
    int iso = 0;
    double focalLengthMm = 0.0;
};

struct AlbumEntry {
    std::string id;          // "sys:recent", "sys:favourites", or normalized dir path
    std::string title;
    std::string path;
    int64_t folderId = 0;
    int64_t itemCount = 0;
    int64_t coverMediaId = 0;
    std::string coverThumbPath;
    std::string coverMediaPath;
    bool isSystem = false;
    bool hasSubfolders = false;
};

struct CollectionSummary {
    int64_t videosCount = 0;
    int64_t screenshotsCount = 0;
    int64_t documentsCount = 0;
    int64_t locationsCount = 0;
    int64_t musicCount = 0;
    int64_t favouritesCount = 0;
    int64_t recentCount = 0;
};

struct FolderOverlapInfo {
    OverlapKind kind = OverlapKind::None;
    std::vector<LibraryFolder> conflictingFolders;
    std::string message;
};

struct AddFolderResult {
    bool added = false;
    int64_t folderId = 0;
    FolderOverlapInfo overlap;
    std::string errorMessage;
};

struct GalleryQueryOptions {
    int64_t folderId = 0;        // 0 = all active folders
    std::string parentDirExact;  // non-empty filters to exact directory (for Album view)
    std::string searchText;
    bool includeImages = true;
    bool includeVideos = true;
    bool includeAudio = false;   // Audio never mixes into Pictures grid by default
    bool favouritesOnly = false;
    bool recentOnly = false;     // Last 30 days
    bool locationsOnly = false;  // Items with GPS coordinates
    bool screenshotsOnly = false;
    SortOrder sortOrder = SortOrder::DateDesc;
    int limit = 200;
    int offset = 0;
};

struct IndexStats {
    int64_t totalFolders = 0;
    int64_t activeFolders = 0;
    int64_t totalItems = 0;
    int64_t imageCount = 0;
    int64_t videoCount = 0;
    int64_t audioCount = 0;
};

struct ReconcileReport {
    int64_t foldersChecked = 0;
    int64_t added = 0;
    int64_t updated = 0;
    int64_t renamed = 0;
    int64_t deleted = 0;
    int64_t errors = 0;
};

} // namespace fg
