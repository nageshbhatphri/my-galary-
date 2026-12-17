#include "fg/media_repository.hpp"
#include "fg/file_classifier.hpp"

#include <chrono>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>

namespace fg {

namespace {

int64_t nowEpochMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

LibraryFolder readFolderRow(const Statement& s) {
    LibraryFolder f;
    f.id = s.columnInt64(0);
    f.name = s.columnText(1);
    f.path = s.columnText(2);
    f.includeSubfolders = s.columnInt(3) != 0;
    f.enabled = s.columnInt(4) != 0;
    f.removedFromGallery = s.columnInt(5) != 0;
    f.status = static_cast<FolderStatus>(s.columnInt(6));
    f.itemCount = s.columnInt64(7);
    f.lastScanAtMs = s.columnInt64(8);
    f.createdAtMs = s.columnInt64(9);
    return f;
}

MediaItem readMediaRow(const Statement& s) {
    MediaItem m;
    m.id = s.columnInt64(0);
    m.folderId = s.columnInt64(1);
    m.path = s.columnText(2);
    m.parentDir = s.columnText(3);
    m.name = s.columnText(4);
    m.ext = s.columnText(5);
    m.mediaType = static_cast<MediaType>(s.columnInt(6));
    m.sizeBytes = s.columnInt64(7);
    m.modifiedTimeNs = s.columnInt64(8);
    m.dateTakenMs = s.columnInt64(9);
    m.durationMs = s.columnInt64(10);
    m.width = s.columnInt(11);
    m.height = s.columnInt(12);
    m.orientation = s.columnInt(13);
    m.gpsLat = s.columnOptionalDouble(14);
    m.gpsLon = s.columnOptionalDouble(15);
    m.locationName = s.columnText(16);
    m.thumbPath = s.columnText(17);
    m.thumbMtimeNs = s.columnInt64(18);
    m.thumbSizeBytes = s.columnInt64(19);
    m.rating = s.columnInt(20);
    m.favourite = s.columnInt(21) != 0;
    m.fastHash = s.columnText(22);
    m.sha256Hash = s.columnText(23);
    m.phash = static_cast<uint64_t>(s.columnInt64(24));
    m.hasPhash = s.columnInt(25) != 0;
    m.burstGroupId = s.columnInt64(26);
    m.isLocked = s.columnInt(27) != 0;
    m.deletedAtMs = s.columnInt64(28);
    m.indexedAtMs = s.columnInt64(29);
    m.resumePosMs = s.columnInt64(30);
    m.decodeFailed = s.columnInt(31) != 0;
    return m;
}

constexpr const char* kSelectFolderCols =
    "id, name, path, include_subfolders, enabled, removed_from_gallery, "
    "status, item_count, last_scan_at_ms, created_at_ms";

constexpr const char* kSelectMediaCols =
    "m.id, m.folder_id, m.path, m.parent_dir, m.name, m.ext, m.media_type, "
    "m.size_bytes, m.modified_time_ns, m.date_taken_ms, m.duration_ms, "
    "m.width, m.height, m.orientation, m.gps_lat, m.gps_lon, m.location_name, "
    "m.thumb_path, m.thumb_mtime_ns, m.thumb_size_bytes, m.rating, m.favourite, "
    "m.fast_hash, m.sha256_hash, m.phash, m.has_phash, m.burst_group_id, "
    "m.is_locked, m.deleted_at_ms, m.indexed_at_ms, m.resume_pos_ms, m.decode_failed";

void appendGalleryWhereClause(std::ostringstream& sql,
                              const GalleryQueryOptions& opts,
                              std::vector<std::string>& textBinds,
                              std::vector<int64_t>& intBinds) {
    sql << " FROM media_items m "
        << " JOIN library_folders f ON f.id = m.folder_id "
        << " WHERE f.enabled = 1 "
        << " AND f.removed_from_gallery = 0 "
        << " AND m.is_locked = 0 "
        << " AND m.deleted_at_ms = 0 "
        << " AND (f.include_subfolders = 1 OR m.parent_dir = f.path) ";

    if (opts.folderId > 0) {
        sql << " AND m.folder_id = ? ";
        intBinds.push_back(opts.folderId);
    }

    if (!opts.parentDirExact.empty()) {
        sql << " AND m.parent_dir = ? ";
        textBinds.push_back(opts.parentDirExact);
    }

    std::vector<int> allowedTypes;
    if (opts.includeImages) allowedTypes.push_back(static_cast<int>(MediaType::Image));
    if (opts.includeVideos) allowedTypes.push_back(static_cast<int>(MediaType::Video));
    if (opts.includeAudio)  allowedTypes.push_back(static_cast<int>(MediaType::Audio));

    if (allowedTypes.empty()) {
        sql << " AND 1 = 0 ";
    } else {
        sql << " AND m.media_type IN (";
        for (size_t i = 0; i < allowedTypes.size(); ++i) {
            if (i > 0) sql << ',';
            sql << allowedTypes[i];
        }
        sql << ") ";
    }

    if (opts.favouritesOnly) {
        sql << " AND m.favourite = 1 ";
    }
    if (opts.recentOnly) {
        const int64_t thirtyDaysAgoMs = nowEpochMs() - (30LL * 24LL * 3600LL * 1000LL);
        sql << " AND m.date_taken_ms >= ? ";
        intBinds.push_back(thirtyDaysAgoMs);
    }
    if (opts.locationsOnly) {
        sql << " AND m.gps_lat IS NOT NULL AND m.gps_lon IS NOT NULL ";
    }
    if (opts.screenshotsOnly) {
        sql << " AND (LOWER(m.name) LIKE '%screenshot%' OR LOWER(m.parent_dir) LIKE '%screenshot%') ";
    }

    if (!opts.searchText.empty()) {
        sql << " AND (m.name LIKE ? ESCAPE '\\' OR m.path LIKE ? ESCAPE '\\' OR m.location_name LIKE ? ESCAPE '\\') ";
        std::string escaped;
        escaped.reserve(opts.searchText.size() + 4);
        escaped.push_back('%');
        for (char c : opts.searchText) {
            if (c == '%' || c == '_' || c == '\\') {
                escaped.push_back('\\');
            }
            escaped.push_back(c);
        }
        escaped.push_back('%');
        textBinds.push_back(escaped);
        textBinds.push_back(escaped);
        textBinds.push_back(escaped);
    }
}

void bindUpsertParams(Statement& s, const MediaItem& item) {
    s.bind(1, item.folderId);
    s.bind(2, item.path);
    s.bind(3, item.parentDir);
    s.bind(4, item.name);
    s.bind(5, item.ext);
    s.bind(6, static_cast<int>(item.mediaType));
    s.bind(7, item.sizeBytes);
    s.bind(8, item.modifiedTimeNs);
    s.bind(9, item.dateTakenMs);
    s.bind(10, item.durationMs);
    s.bind(11, item.width);
    s.bind(12, item.height);
    s.bind(13, item.orientation);
    s.bindOptionalDouble(14, item.gpsLat);
    s.bindOptionalDouble(15, item.gpsLon);
    s.bind(16, item.locationName);
    s.bind(17, item.thumbPath);
    s.bind(18, item.thumbMtimeNs);
    s.bind(19, item.thumbSizeBytes);
    s.bind(20, item.rating);
    s.bind(21, item.favourite ? 1 : 0);
    s.bind(22, item.fastHash);
    s.bind(23, item.sha256Hash);
    s.bind(24, static_cast<int64_t>(item.phash));
    s.bind(25, item.hasPhash ? 1 : 0);
    s.bind(26, item.burstGroupId);
    s.bind(27, item.isLocked ? 1 : 0);
    s.bind(28, item.deletedAtMs);
    s.bind(29, item.indexedAtMs);
    s.bind(30, item.resumePosMs);
    s.bind(31, item.decodeFailed ? 1 : 0);
}

constexpr const char* kUpsertMediaSql = R"SQL(
    INSERT INTO media_items (
        folder_id, path, parent_dir, name, ext, media_type,
        size_bytes, modified_time_ns, date_taken_ms, duration_ms,
        width, height, orientation, gps_lat, gps_lon, location_name,
        thumb_path, thumb_mtime_ns, thumb_size_bytes, rating, favourite,
        fast_hash, sha256_hash, phash, has_phash, burst_group_id,
        is_locked, deleted_at_ms, indexed_at_ms, resume_pos_ms, decode_failed
    ) VALUES (
        ?, ?, ?, ?, ?, ?,
        ?, ?, ?, ?,
        ?, ?, ?, ?, ?, ?,
        ?, ?, ?, ?, ?,
        ?, ?, ?, ?, ?,
        ?, ?, ?, ?, ?
    )
    ON CONFLICT(path) DO UPDATE SET
        folder_id = excluded.folder_id,
        parent_dir = excluded.parent_dir,
        name = excluded.name,
        ext = excluded.ext,
        media_type = excluded.media_type,
        size_bytes = excluded.size_bytes,
        modified_time_ns = excluded.modified_time_ns,
        date_taken_ms = CASE WHEN excluded.date_taken_ms > 0 THEN excluded.date_taken_ms ELSE media_items.date_taken_ms END,
        width = CASE WHEN excluded.width > 0 THEN excluded.width ELSE media_items.width END,
        height = CASE WHEN excluded.height > 0 THEN excluded.height ELSE media_items.height END,
        orientation = CASE WHEN excluded.orientation > 1 THEN excluded.orientation ELSE media_items.orientation END,
        gps_lat = COALESCE(excluded.gps_lat, media_items.gps_lat),
        gps_lon = COALESCE(excluded.gps_lon, media_items.gps_lon),
        indexed_at_ms = excluded.indexed_at_ms;
)SQL";

} // namespace

MediaRepository::MediaRepository(Database& db) : db_(db) {}

int64_t MediaRepository::insertFolder(const LibraryFolder& folder) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(R"SQL(
        INSERT INTO library_folders (
            name, path, include_subfolders, enabled, removed_from_gallery,
            status, item_count, last_scan_at_ms, created_at_ms
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?);
    )SQL");
    s.bind(1, folder.name);
    s.bind(2, folder.path);
    s.bind(3, folder.includeSubfolders ? 1 : 0);
    s.bind(4, folder.enabled ? 1 : 0);
    s.bind(5, folder.removedFromGallery ? 1 : 0);
    s.bind(6, static_cast<int>(folder.status));
    s.bind(7, folder.itemCount);
    s.bind(8, folder.lastScanAtMs);
    s.bind(9, folder.createdAtMs);
    s.execute();
    return db_.lastInsertRowId();
}

std::optional<LibraryFolder> MediaRepository::getFolderById(int64_t id) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(std::string("SELECT ") + kSelectFolderCols +
                         " FROM library_folders WHERE id = ?;");
    s.bind(1, id);
    if (s.step()) return readFolderRow(s);
    return std::nullopt;
}

std::optional<LibraryFolder> MediaRepository::getFolderByPath(const std::string& canonicalPath) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(std::string("SELECT ") + kSelectFolderCols +
                         " FROM library_folders WHERE path = ?;");
    s.bind(1, canonicalPath);
    if (s.step()) return readFolderRow(s);
    return std::nullopt;
}

std::vector<LibraryFolder> MediaRepository::listFolders(bool includeRemoved) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    std::string sql = std::string("SELECT ") + kSelectFolderCols + " FROM library_folders ";
    if (!includeRemoved) {
        sql += " WHERE removed_from_gallery = 0 ";
    }
    sql += " ORDER BY created_at_ms ASC, id ASC;";

    auto s = db_.prepare(sql);
    std::vector<LibraryFolder> out;
    while (s.step()) {
        out.push_back(readFolderRow(s));
    }
    return out;
}

void MediaRepository::updateFolderIncludeSubfolders(int64_t folderId, bool include) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("UPDATE library_folders SET include_subfolders = ? WHERE id = ?;");
    s.bind(1, include ? 1 : 0);
    s.bind(2, folderId);
    s.execute();
}

void MediaRepository::updateFolderEnabled(int64_t folderId, bool enabled) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("UPDATE library_folders SET enabled = ? WHERE id = ?;");
    s.bind(1, enabled ? 1 : 0);
    s.bind(2, folderId);
    s.execute();
}

void MediaRepository::updateFolderRemoved(int64_t folderId, bool removed) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("UPDATE library_folders SET removed_from_gallery = ? WHERE id = ?;");
    s.bind(1, removed ? 1 : 0);
    s.bind(2, folderId);
    s.execute();
}

void MediaRepository::updateFolderStatus(int64_t folderId, FolderStatus status) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("UPDATE library_folders SET status = ? WHERE id = ?;");
    s.bind(1, static_cast<int>(status));
    s.bind(2, folderId);
    s.execute();
}

void MediaRepository::updateFolderScanMeta(int64_t folderId, int64_t itemCount, int64_t lastScanAtMs) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("UPDATE library_folders SET item_count = ?, last_scan_at_ms = ? WHERE id = ?;");
    s.bind(1, itemCount);
    s.bind(2, lastScanAtMs);
    s.bind(3, folderId);
    s.execute();
}

void MediaRepository::refreshFolderItemCount(int64_t folderId) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto f = getFolderById(folderId);
    if (!f) return;

    auto s = db_.prepare(R"SQL(
        SELECT COUNT(*)
        FROM media_items m
        JOIN library_folders f ON f.id = m.folder_id
        WHERE m.folder_id = ?
          AND m.is_locked = 0
          AND m.deleted_at_ms = 0
          AND (f.include_subfolders = 1 OR m.parent_dir = f.path);
    )SQL");
    s.bind(1, folderId);
    int64_t count = 0;
    if (s.step()) count = s.columnInt64(0);

    auto u = db_.prepare("UPDATE library_folders SET item_count = ? WHERE id = ?;");
    u.bind(1, count);
    u.bind(2, folderId);
    u.execute();
}

void MediaRepository::deleteFolder(int64_t folderId) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("DELETE FROM library_folders WHERE id = ?;");
    s.bind(1, folderId);
    s.execute();
}

int64_t MediaRepository::upsertMediaItem(const MediaItem& item) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(kUpsertMediaSql);
    bindUpsertParams(s, item);
    s.execute();
    auto existing = getMediaByPath(item.path);
    return existing ? existing->id : db_.lastInsertRowId();
}

void MediaRepository::upsertMediaBatch(const std::vector<MediaItem>& items) {
    if (items.empty()) return;
    Transaction tx(db_);
    auto s = db_.prepare(kUpsertMediaSql);
    for (const auto& item : items) {
        s.reset();
        bindUpsertParams(s, item);
        s.execute();
    }
    tx.commit();
}

std::optional<MediaItem> MediaRepository::getMediaById(int64_t id) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(std::string("SELECT ") + kSelectMediaCols + " FROM media_items m WHERE m.id = ?;");
    s.bind(1, id);
    if (s.step()) return readMediaRow(s);
    return std::nullopt;
}

std::optional<MediaItem> MediaRepository::getMediaByPath(const std::string& canonicalPath) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(std::string("SELECT ") + kSelectMediaCols + " FROM media_items m WHERE m.path = ?;");
    s.bind(1, canonicalPath);
    if (s.step()) return readMediaRow(s);
    return std::nullopt;
}

std::vector<MediaItem> MediaRepository::listMediaForFolder(int64_t folderId) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(std::string("SELECT ") + kSelectMediaCols +
                         " FROM media_items m WHERE m.folder_id = ? AND m.deleted_at_ms = 0;");
    s.bind(1, folderId);
    std::vector<MediaItem> out;
    while (s.step()) out.push_back(readMediaRow(s));
    return out;
}

void MediaRepository::deleteMediaByIds(const std::vector<int64_t>& ids) {
    if (ids.empty()) return;
    Transaction tx(db_);
    auto s = db_.prepare("DELETE FROM media_items WHERE id = ?;");
    for (int64_t id : ids) {
        s.reset();
        s.bind(1, id);
        s.execute();
    }
    tx.commit();
}

void MediaRepository::deleteMediaByPath(const std::string& canonicalPath) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("DELETE FROM media_items WHERE path = ?;");
    s.bind(1, canonicalPath);
    s.execute();
}

void MediaRepository::renameMediaPath(int64_t itemId,
                                      const std::string& newPath,
                                      const std::string& newParentDir,
                                      const std::string& newName,
                                      const std::string& newExt,
                                      int64_t modifiedTimeNs) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(R"SQL(
        UPDATE media_items
        SET path = ?, parent_dir = ?, name = ?, ext = ?, modified_time_ns = ?
        WHERE id = ?;
    )SQL");
    s.bind(1, newPath);
    s.bind(2, newParentDir);
    s.bind(3, newName);
    s.bind(4, newExt);
    s.bind(5, modifiedTimeNs);
    s.bind(6, itemId);
    s.execute();
}

void MediaRepository::updateThumbnailState(int64_t itemId,
                                           const std::string& thumbPath,
                                           int64_t thumbMtimeNs,
                                           int64_t thumbSizeBytes,
                                           int width,
                                           int height,
                                           int orientation,
                                           int64_t durationMs,
                                           bool decodeFailed) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(R"SQL(
        UPDATE media_items
        SET thumb_path = ?,
            thumb_mtime_ns = ?,
            thumb_size_bytes = ?,
            width = CASE WHEN ? > 0 THEN ? ELSE width END,
            height = CASE WHEN ? > 0 THEN ? ELSE height END,
            orientation = CASE WHEN ? >= 1 THEN ? ELSE orientation END,
            duration_ms = CASE WHEN ? > 0 THEN ? ELSE duration_ms END,
            decode_failed = ?
        WHERE id = ?;
    )SQL");
    s.bind(1, thumbPath);
    s.bind(2, thumbMtimeNs);
    s.bind(3, thumbSizeBytes);
    s.bind(4, width);
    s.bind(5, width);
    s.bind(6, height);
    s.bind(7, height);
    s.bind(8, orientation);
    s.bind(9, orientation);
    s.bind(10, durationMs);
    s.bind(11, durationMs);
    s.bind(12, decodeFailed ? 1 : 0);
    s.bind(13, itemId);
    s.execute();
}

void MediaRepository::invalidateAllThumbnails() {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    db_.execute("UPDATE media_items SET thumb_path = '', thumb_mtime_ns = 0, thumb_size_bytes = 0, decode_failed = 0;");
}

void MediaRepository::updateHashes(int64_t itemId,
                                   const std::string& fastHash,
                                   const std::string& sha256Hash,
                                   uint64_t phash,
                                   bool hasPhash) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(R"SQL(
        UPDATE media_items
        SET fast_hash = ?, sha256_hash = ?, phash = ?, has_phash = ?
        WHERE id = ?;
    )SQL");
    s.bind(1, fastHash);
    s.bind(2, sha256Hash);
    s.bind(3, static_cast<int64_t>(phash));
    s.bind(4, hasPhash ? 1 : 0);
    s.bind(5, itemId);
    s.execute();
}

void MediaRepository::setFavourite(int64_t itemId, bool fav) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("UPDATE media_items SET favourite = ? WHERE id = ?;");
    s.bind(1, fav ? 1 : 0);
    s.bind(2, itemId);
    s.execute();
}

void MediaRepository::updateResumePosition(int64_t itemId, int64_t posMs) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("UPDATE media_items SET resume_pos_ms = ? WHERE id = ?;");
    s.bind(1, posMs);
    s.bind(2, itemId);
    s.execute();
}

std::vector<MediaItem> MediaRepository::queryGallery(const GalleryQueryOptions& opts) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    std::ostringstream sql;
    std::vector<std::string> textBinds;
    std::vector<int64_t> intBinds;

    sql << "SELECT " << kSelectMediaCols;
    appendGalleryWhereClause(sql, opts, textBinds, intBinds);

    switch (opts.sortOrder) {
        case SortOrder::DateAsc:
            sql << " ORDER BY m.date_taken_ms ASC, m.modified_time_ns ASC, m.id ASC ";
            break;
        case SortOrder::NameAsc:
            sql << " ORDER BY m.name COLLATE NOCASE ASC, m.id ASC ";
            break;
        case SortOrder::SizeDesc:
            sql << " ORDER BY m.size_bytes DESC, m.id DESC ";
            break;
        case SortOrder::DateDesc:
        default:
            sql << " ORDER BY m.date_taken_ms DESC, m.modified_time_ns DESC, m.id DESC ";
            break;
    }

    sql << " LIMIT ? OFFSET ?;";

    auto s = db_.prepare(sql.str());
    int idx = 1;
    for (int64_t v : intBinds) s.bind(idx++, v);
    for (const auto& t : textBinds) s.bind(idx++, t);
    s.bind(idx++, opts.limit);
    s.bind(idx++, opts.offset);

    std::vector<MediaItem> out;
    while (s.step()) out.push_back(readMediaRow(s));
    return out;
}

int64_t MediaRepository::countGallery(const GalleryQueryOptions& opts) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    std::ostringstream sql;
    std::vector<std::string> textBinds;
    std::vector<int64_t> intBinds;

    sql << "SELECT COUNT(*) ";
    appendGalleryWhereClause(sql, opts, textBinds, intBinds);

    auto s = db_.prepare(sql.str());
    int idx = 1;
    for (int64_t v : intBinds) s.bind(idx++, v);
    for (const auto& t : textBinds) s.bind(idx++, t);

    if (s.step()) return s.columnInt64(0);
    return 0;
}

std::vector<AlbumEntry> MediaRepository::listAlbums(const std::string& parentPath) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    std::vector<AlbumEntry> out;

    const std::string normParent = FileClassifier::normalizePath(parentPath);

    if (normParent.empty()) {
        // System albums first: Recent & Favourites
        const auto summary = getCollectionSummary();
        {
            AlbumEntry recent;
            recent.id = "sys:recent";
            recent.title = "Recent";
            recent.itemCount = summary.recentCount;
            recent.isSystem = true;
            GalleryQueryOptions q;
            q.recentOnly = true;
            q.limit = 1;
            auto top = queryGallery(q);
            if (!top.empty()) {
                recent.coverMediaId = top.front().id;
                recent.coverThumbPath = top.front().thumbPath;
                recent.coverMediaPath = top.front().path;
            }
            out.push_back(std::move(recent));
        }
        {
            AlbumEntry fav;
            fav.id = "sys:favourites";
            fav.title = "Favourites";
            fav.itemCount = summary.favouritesCount;
            fav.isSystem = true;
            GalleryQueryOptions q;
            q.favouritesOnly = true;
            q.limit = 1;
            auto top = queryGallery(q);
            if (!top.empty()) {
                fav.coverMediaId = top.front().id;
                fav.coverThumbPath = top.front().thumbPath;
                fav.coverMediaPath = top.front().path;
            }
            out.push_back(std::move(fav));
        }

        // Top-level library folders
        const auto folders = listFolders(false);
        for (const auto& f : folders) {
            if (!f.enabled) continue;
            AlbumEntry a;
            a.id = f.path;
            a.title = f.name;
            a.path = f.path;
            a.folderId = f.id;
            a.itemCount = f.itemCount;
            a.hasSubfolders = f.includeSubfolders;

            GalleryQueryOptions q;
            q.folderId = f.id;
            q.limit = 1;
            auto top = queryGallery(q);
            if (!top.empty()) {
                a.coverMediaId = top.front().id;
                a.coverThumbPath = top.front().thumbPath;
                a.coverMediaPath = top.front().path;
            }
            out.push_back(std::move(a));
        }
        return out;
    }

    // Nested subfolders under normParent
    auto s = db_.prepare(R"SQL(
        SELECT m.parent_dir, COUNT(*), MAX(m.id), m.thumb_path, m.path, m.folder_id
        FROM media_items m
        JOIN library_folders f ON f.id = m.folder_id
        WHERE f.enabled = 1
          AND f.removed_from_gallery = 0
          AND f.include_subfolders = 1
          AND m.is_locked = 0
          AND m.deleted_at_ms = 0
          AND m.media_type IN (1, 2)
          AND m.parent_dir LIKE ? ESCAPE '\'
        GROUP BY m.parent_dir
        ORDER BY m.parent_dir ASC;
    )SQL");

    std::string prefix = normParent;
    if (prefix.back() != '/') prefix.push_back('/');
    std::string escaped;
    for (char c : prefix) {
        if (c == '%' || c == '_' || c == '\\') escaped.push_back('\\');
        escaped.push_back(c);
    }
    escaped.push_back('%');
    s.bind(1, escaped);

    struct SubAgg {
        int64_t folderId = 0;
        int64_t count = 0;
        int64_t coverId = 0;
        std::string coverThumb;
        std::string coverPath;
        bool hasDeeper = false;
    };
    std::map<std::string, SubAgg> directChildren;

    while (s.step()) {
        const std::string dir = s.columnText(0);
        const int64_t cnt = s.columnInt64(1);
        const int64_t covId = s.columnInt64(2);
        const std::string covThumb = s.columnText(3);
        const std::string covPath = s.columnText(4);
        const int64_t fId = s.columnInt64(5);

        if (dir.size() <= prefix.size()) continue;
        const std::string rel = dir.substr(prefix.size());
        const size_t slash = rel.find('/');
        const std::string immediate = (slash == std::string::npos) ? rel : rel.substr(0, slash);
        const std::string childPath = prefix + immediate;

        auto& agg = directChildren[childPath];
        agg.folderId = fId;
        agg.count += cnt;
        if (slash != std::string::npos) agg.hasDeeper = true;
        if (agg.coverId == 0) {
            agg.coverId = covId;
            agg.coverThumb = covThumb;
            agg.coverPath = covPath;
        }
    }

    for (const auto& [childPath, agg] : directChildren) {
        AlbumEntry a;
        a.id = childPath;
        a.path = childPath;
        a.title = std::filesystem::path(childPath).filename().string();
        a.folderId = agg.folderId;
        a.itemCount = agg.count;
        a.coverMediaId = agg.coverId;
        a.coverThumbPath = agg.coverThumb;
        a.coverMediaPath = agg.coverPath;
        a.hasSubfolders = agg.hasDeeper;
        out.push_back(std::move(a));
    }

    return out;
}

CollectionSummary MediaRepository::getCollectionSummary() {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    CollectionSummary sum;
    const int64_t thirtyDaysAgoMs = nowEpochMs() - (30LL * 24LL * 3600LL * 1000LL);

    auto s = db_.prepare(R"SQL(
        SELECT
            COALESCE(SUM(CASE WHEN m.media_type = 2 THEN 1 ELSE 0 END), 0),
            COALESCE(SUM(CASE WHEN m.media_type = 1 AND (LOWER(m.name) LIKE '%screenshot%' OR LOWER(m.parent_dir) LIKE '%screenshot%') THEN 1 ELSE 0 END), 0),
            COALESCE(SUM(CASE WHEN m.media_type = 1 AND (LOWER(m.name) LIKE '%scan%' OR LOWER(m.name) LIKE '%doc%' OR LOWER(m.parent_dir) LIKE '%document%') THEN 1 ELSE 0 END), 0),
            COALESCE(SUM(CASE WHEN m.gps_lat IS NOT NULL AND m.gps_lon IS NOT NULL THEN 1 ELSE 0 END), 0),
            COALESCE(SUM(CASE WHEN m.media_type = 3 THEN 1 ELSE 0 END), 0),
            COALESCE(SUM(CASE WHEN m.media_type IN (1, 2) AND m.favourite = 1 THEN 1 ELSE 0 END), 0),
            COALESCE(SUM(CASE WHEN m.media_type IN (1, 2) AND m.date_taken_ms >= ? THEN 1 ELSE 0 END), 0)
        FROM media_items m
        JOIN library_folders f ON f.id = m.folder_id
        WHERE f.enabled = 1
          AND f.removed_from_gallery = 0
          AND m.is_locked = 0
          AND m.deleted_at_ms = 0
          AND (f.include_subfolders = 1 OR m.parent_dir = f.path);
    )SQL");
    s.bind(1, thirtyDaysAgoMs);
    if (s.step()) {
        sum.videosCount = s.columnInt64(0);
        sum.screenshotsCount = s.columnInt64(1);
        sum.documentsCount = s.columnInt64(2);
        sum.locationsCount = s.columnInt64(3);
        sum.musicCount = s.columnInt64(4);
        sum.favouritesCount = s.columnInt64(5);
        sum.recentCount = s.columnInt64(6);
    }
    return sum;
}

IndexStats MediaRepository::getStats() {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    IndexStats stats;
    {
        auto s = db_.prepare(R"SQL(
            SELECT
                COUNT(*),
                COALESCE(SUM(CASE WHEN enabled = 1 AND removed_from_gallery = 0 THEN 1 ELSE 0 END), 0)
            FROM library_folders;
        )SQL");
        if (s.step()) {
            stats.totalFolders = s.columnInt64(0);
            stats.activeFolders = s.columnInt64(1);
        }
    }
    {
        auto s = db_.prepare(R"SQL(
            SELECT
                COUNT(*),
                COALESCE(SUM(CASE WHEN m.media_type = 1 THEN 1 ELSE 0 END), 0),
                COALESCE(SUM(CASE WHEN m.media_type = 2 THEN 1 ELSE 0 END), 0),
                COALESCE(SUM(CASE WHEN m.media_type = 3 THEN 1 ELSE 0 END), 0)
            FROM media_items m
            JOIN library_folders f ON f.id = m.folder_id
            WHERE f.enabled = 1
              AND f.removed_from_gallery = 0
              AND m.is_locked = 0
              AND m.deleted_at_ms = 0
              AND (f.include_subfolders = 1 OR m.parent_dir = f.path);
        )SQL");
        if (s.step()) {
            stats.totalItems = s.columnInt64(0);
            stats.imageCount = s.columnInt64(1);
            stats.videoCount = s.columnInt64(2);
            stats.audioCount = s.columnInt64(3);
        }
    }
    return stats;
}

int64_t MediaRepository::pushUndoAction(const std::string& actionType,
                                        const std::string& payloadJson,
                                        int64_t createdAtMs) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(
        "INSERT INTO undo_history (action_type, payload_json, created_at_ms) VALUES (?, ?, ?);");
    s.bind(1, actionType);
    s.bind(2, payloadJson);
    s.bind(3, createdAtMs);
    s.execute();
    return db_.lastInsertRowId();
}

std::optional<std::pair<int64_t, std::pair<std::string, std::string>>>
MediaRepository::peekLatestUndoAction(const std::string& actionTypeFilter) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    std::string sql = "SELECT id, action_type, payload_json FROM undo_history ";
    if (!actionTypeFilter.empty()) sql += " WHERE action_type = ? ";
    sql += " ORDER BY id DESC LIMIT 1;";
    auto s = db_.prepare(sql);
    if (!actionTypeFilter.empty()) s.bind(1, actionTypeFilter);
    if (s.step()) {
        return std::make_pair(s.columnInt64(0), std::make_pair(s.columnText(1), s.columnText(2)));
    }
    return std::nullopt;
}

void MediaRepository::deleteUndoAction(int64_t undoId) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("DELETE FROM undo_history WHERE id = ?;");
    s.bind(1, undoId);
    s.execute();
}

void MediaRepository::setSetting(const std::string& key, const std::string& value) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare(R"SQL(
        INSERT INTO app_settings (key, value) VALUES (?, ?)
        ON CONFLICT(key) DO UPDATE SET value = excluded.value;
    )SQL");
    s.bind(1, key);
    s.bind(2, value);
    s.execute();
}

std::optional<std::string> MediaRepository::getSetting(const std::string& key) {
    std::lock_guard<std::recursive_mutex> lock(db_.mutex());
    auto s = db_.prepare("SELECT value FROM app_settings WHERE key = ?;");
    s.bind(1, key);
    if (s.step()) return s.columnText(0);
    return std::nullopt;
}

} // namespace fg
