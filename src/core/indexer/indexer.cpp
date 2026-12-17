#include "fg/indexer.hpp"
#include "fg/file_classifier.hpp"
#include "fg/logger.hpp"
#include "fg/metadata_extractor.hpp"

#include <chrono>
#include <filesystem>
#include <unordered_map>
#include <unordered_set>

namespace fg {

namespace {

int64_t nowEpochMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

int64_t fileTimeToNs(std::filesystem::file_time_type ft) {
    using namespace std::chrono;
    const auto sysTime = time_point_cast<nanoseconds>(
        std::filesystem::file_time_type::clock::to_sys(ft));
    return sysTime.time_since_epoch().count();
}

int64_t fileTimeToMs(std::filesystem::file_time_type ft) {
    return fileTimeToNs(ft) / 1'000'000LL;
}

struct DiskFileEntry {
    std::string path;
    std::string parentDir;
    std::string name;
    std::string ext;
    MediaType mediaType = MediaType::Unknown;
    int64_t sizeBytes = 0;
    int64_t modifiedTimeNs = 0;
    int64_t dateTakenMs = 0;
};

struct RenameMatchKey {
    int64_t sizeBytes = 0;
    int64_t modifiedTimeNs = 0;
    MediaType mediaType = MediaType::Unknown;

    bool operator==(const RenameMatchKey& other) const = default;
};

struct RenameMatchHash {
    size_t operator()(const RenameMatchKey& k) const {
        size_t h1 = std::hash<int64_t>{}(k.sizeBytes);
        size_t h2 = std::hash<int64_t>{}(k.modifiedTimeNs);
        size_t h3 = std::hash<int>{}(static_cast<int>(k.mediaType));
        return h1 ^ (h2 << 1) ^ (h3 << 2);
    }
};

} // namespace

Indexer::Indexer(MediaRepository& repo,
                 LibraryManager& libraryManager,
                 ThreadPool& pool,
                 std::unique_ptr<IFileWatcher> watcher)
    : repo_(repo),
      libraryManager_(libraryManager),
      pool_(pool),
      watcher_(watcher ? std::move(watcher) : createPlatformFileWatcher()) {
    if (watcher_) {
        watcher_->setCallback([this](const FileWatchEvent& ev) {
            handleWatchEvent(ev);
        });
    }
}

Indexer::~Indexer() {
    stopWatching();
}

IndexStats Indexer::hydrateInstantStartup() {
    // Pure SQLite query: zero filesystem scanning so app launches immediately
    const auto stats = repo_.getStats();
    FG_LOG_INFO("indexer", "Instant startup hydrated from SQLite: " +
                               std::to_string(stats.totalItems) + " items across " +
                               std::to_string(stats.activeFolders) + " active folders");
    return stats;
}

void Indexer::reconcileAllAsync() {
    pool_.enqueue(TaskPriority::Normal, [this]() {
        libraryManager_.refreshAllStatuses();
        const auto folders = libraryManager_.listFolders(false);
        for (const auto& f : folders) {
            if (f.enabled && f.status == FolderStatus::Ok) {
                reconcileFolderAsync(f.id);
            }
        }
        syncWatchers();
    });
}

void Indexer::reconcileFolderAsync(int64_t folderId) {
    pool_.enqueue(TaskPriority::Normal, [this, folderId]() {
        reconcileFolderSync(folderId);
    });
}

void Indexer::fullScanFolderAsync(int64_t folderId) {
    pool_.enqueue(TaskPriority::High, [this, folderId]() {
        fullScanFolderSync(folderId);
        syncWatchers();
    });
}

ReconcileReport Indexer::reconcileFolderSync(int64_t folderId) {
    return scanAndReconcileImpl(folderId, false);
}

ReconcileReport Indexer::fullScanFolderSync(int64_t folderId) {
    return scanAndReconcileImpl(folderId, true);
}

ReconcileReport Indexer::scanAndReconcileImpl(int64_t folderId, bool isFullScan) {
    ReconcileReport report;
    auto folderOpt = repo_.getFolderById(folderId);
    if (!folderOpt || folderOpt->removedFromGallery || !folderOpt->enabled) {
        return report;
    }

    libraryManager_.refreshAllStatuses();
    folderOpt = repo_.getFolderById(folderId);
    if (!folderOpt || folderOpt->status != FolderStatus::Ok) {
        return report;
    }

    ++activeScans_;
    struct Guard {
        std::atomic<int>& c;
        ~Guard() { --c; }
    } scanGuard{activeScans_};

    report.foldersChecked = 1;
    const LibraryFolder folder = *folderOpt;
    const std::filesystem::path rootPath(folder.path);

    std::unordered_map<std::string, DiskFileEntry> diskMap;
    auto collectEntry = [&](const std::filesystem::directory_entry& de) {
        std::error_code ec;
        if (!de.is_regular_file(ec) || ec) {
            return;
        }
        const MediaType mt = FileClassifier::classifyExtension(de.path().extension().string());
        if (mt == MediaType::Unknown) {
            return;
        }
        const auto sz = de.file_size(ec);
        if (ec) {
            ++report.errors;
            return;
        }
        const auto ft = de.last_write_time(ec);
        if (ec) {
            ++report.errors;
            return;
        }

        DiskFileEntry entry;
        entry.path = FileClassifier::normalizePath(de.path());
        entry.parentDir = FileClassifier::normalizePath(de.path().parent_path());
        entry.name = de.path().filename().string();
        entry.ext = FileClassifier::toLowerAscii(de.path().extension().string());
        if (!entry.ext.empty() && entry.ext.front() == '.') {
            entry.ext.erase(entry.ext.begin());
        }
        entry.mediaType = mt;
        entry.sizeBytes = static_cast<int64_t>(sz);
        entry.modifiedTimeNs = fileTimeToNs(ft);
        entry.dateTakenMs = fileTimeToMs(ft);
        diskMap.emplace(entry.path, std::move(entry));
    };

    try {
        std::error_code ec;
        if (folder.includeSubfolders) {
            std::filesystem::recursive_directory_iterator it(
                rootPath,
                std::filesystem::directory_options::skip_permission_denied,
                ec);
            std::filesystem::recursive_directory_iterator end;
            while (it != end && !ec) {
                collectEntry(*it);
                it.increment(ec);
                if (ec) {
                    ++report.errors;
                    ec.clear();
                }
            }
        } else {
            std::filesystem::directory_iterator it(
                rootPath,
                std::filesystem::directory_options::skip_permission_denied,
                ec);
            std::filesystem::directory_iterator end;
            while (it != end && !ec) {
                collectEntry(*it);
                it.increment(ec);
                if (ec) {
                    ++report.errors;
                    ec.clear();
                }
            }
        }
    } catch (const std::exception& ex) {
        ++report.errors;
        FG_LOG_WARN("indexer", std::string("Error scanning folder ") + folder.path + ": " + ex.what());
    }

    const auto existingItems = repo_.listMediaForFolder(folder.id);
    std::unordered_map<std::string, MediaItem> existingByPath;
    existingByPath.reserve(existingItems.size());
    for (const auto& item : existingItems) {
        existingByPath.emplace(item.path, item);
    }

    // Separate missing items (candidates for deletion or rename) and new items
    std::vector<MediaItem> missingItems;
    std::vector<DiskFileEntry> newEntries;
    std::vector<MediaItem> toUpsert;
    const int64_t nowMs = nowEpochMs();

    for (const auto& [path, existing] : existingByPath) {
        if (!diskMap.contains(path)) {
            missingItems.push_back(existing);
        }
    }

    for (const auto& [path, disk] : diskMap) {
        auto it = existingByPath.find(path);
        if (it == existingByPath.end()) {
            newEntries.push_back(disk);
        } else {
            const MediaItem& old = it->second;
            if (isFullScan || old.sizeBytes != disk.sizeBytes || old.modifiedTimeNs != disk.modifiedTimeNs) {
                MediaItem updated = old;
                updated.parentDir = disk.parentDir;
                updated.name = disk.name;
                updated.ext = disk.ext;
                updated.mediaType = disk.mediaType;
                updated.sizeBytes = disk.sizeBytes;
                updated.modifiedTimeNs = disk.modifiedTimeNs;
                if (updated.dateTakenMs == 0) {
                    updated.dateTakenMs = disk.dateTakenMs;
                }
                updated.indexedAtMs = nowMs;
                toUpsert.push_back(std::move(updated));
                if (old.sizeBytes != disk.sizeBytes || old.modifiedTimeNs != disk.modifiedTimeNs) {
                    ++report.updated;
                }
            }
        }
    }

    // Detect renamed / moved files within the same library folder so ratings, favourites, etc. survive
    std::unordered_multimap<RenameMatchKey, size_t, RenameMatchHash> missingByKey;
    for (size_t i = 0; i < missingItems.size(); ++i) {
        if (missingItems[i].sizeBytes > 0) {
            missingByKey.emplace(
                RenameMatchKey{missingItems[i].sizeBytes, missingItems[i].modifiedTimeNs, missingItems[i].mediaType},
                i);
        }
    }

    std::vector<bool> missingConsumed(missingItems.size(), false);
    for (const auto& disk : newEntries) {
        RenameMatchKey key{disk.sizeBytes, disk.modifiedTimeNs, disk.mediaType};
        auto range = missingByKey.equal_range(key);
        bool matchedRename = false;
        for (auto it = range.first; it != range.second; ++it) {
            const size_t idx = it->second;
            if (!missingConsumed[idx]) {
                missingConsumed[idx] = true;
                matchedRename = true;
                const MediaItem& old = missingItems[idx];
                repo_.renameMediaPath(old.id, disk.path, disk.parentDir, disk.name, disk.ext, disk.modifiedTimeNs);
                ++report.renamed;
                break;
            }
        }

        if (!matchedRename) {
            MediaItem item;
            item.folderId = folder.id;
            item.path = disk.path;
            item.parentDir = disk.parentDir;
            item.name = disk.name;
            item.ext = disk.ext;
            item.mediaType = disk.mediaType;
            item.sizeBytes = disk.sizeBytes;
            item.modifiedTimeNs = disk.modifiedTimeNs;
            item.dateTakenMs = disk.dateTakenMs;
            if (disk.mediaType == MediaType::Image) {
                const auto exif = MetadataExtractor::extractImageMetadata(disk.path);
                if (exif.width > 0 && exif.height > 0) {
                    item.width = exif.width;
                    item.height = exif.height;
                }
                item.orientation = exif.orientation;
                if (exif.dateTakenMs > 0) {
                    item.dateTakenMs = exif.dateTakenMs;
                }
                item.gpsLat = exif.gpsLat;
                item.gpsLon = exif.gpsLon;
            }
            item.indexedAtMs = nowMs;
            toUpsert.push_back(std::move(item));
            ++report.added;
        }
    }

    std::vector<int64_t> idsToDelete;
    for (size_t i = 0; i < missingItems.size(); ++i) {
        if (!missingConsumed[i]) {
            idsToDelete.push_back(missingItems[i].id);
            ++report.deleted;
        }
    }

    if (!idsToDelete.empty()) {
        repo_.deleteMediaByIds(idsToDelete);
    }
    if (!toUpsert.empty()) {
        repo_.upsertMediaBatch(toUpsert);
    }

    repo_.refreshFolderItemCount(folder.id);
    auto refreshed = repo_.getFolderById(folder.id);
    repo_.updateFolderScanMeta(folder.id, refreshed ? refreshed->itemCount : 0, nowMs);

    FG_LOG_INFO("indexer",
                std::string(isFullScan ? "Full scan" : "Reconcile") + " complete for " + folder.path +
                    " (+added=" + std::to_string(report.added) +
                    ", updated=" + std::to_string(report.updated) +
                    ", renamed=" + std::to_string(report.renamed) +
                    ", deleted=" + std::to_string(report.deleted) + ")");

    if (report.added > 0 || report.updated > 0 || report.renamed > 0 || report.deleted > 0 || isFullScan) {
        notifyChanged();
    }
    return report;
}

void Indexer::startWatching() {
    syncWatchers();
}

void Indexer::stopWatching() {
    if (watcher_) {
        watcher_->unwatchAll();
    }
}

void Indexer::syncWatchers() {
    if (!watcher_) return;
    watcher_->unwatchAll();
    const auto folders = libraryManager_.listFolders(false);
    for (const auto& f : folders) {
        if (f.enabled && f.status == FolderStatus::Ok) {
            watcher_->watchFolder(f.id, f.path, f.includeSubfolders);
        }
    }
}

void Indexer::handleWatchEvent(const FileWatchEvent& ev) {
    pool_.enqueue(TaskPriority::High, [this, ev]() {
        auto folderOpt = repo_.getFolderById(ev.folderId);
        if (!folderOpt || !folderOpt->enabled || folderOpt->removedFromGallery) {
            return;
        }

        const std::string normPath = FileClassifier::normalizePath(ev.path);
        const std::string normOldPath = FileClassifier::normalizePath(ev.oldPath);

        if (ev.action == FileWatchAction::Removed) {
            repo_.deleteMediaByPath(normPath);
            repo_.refreshFolderItemCount(ev.folderId);
            notifyChanged();
            return;
        }

        if (ev.action == FileWatchAction::Renamed && !normOldPath.empty()) {
            const std::filesystem::path p(normPath);
            if (!FileClassifier::isSupportedMedia(p)) {
                repo_.deleteMediaByPath(normOldPath);
                repo_.refreshFolderItemCount(ev.folderId);
                notifyChanged();
                return;
            }
            if (auto existing = repo_.getMediaByPath(normOldPath)) {
                std::error_code ec;
                const auto ft = std::filesystem::last_write_time(p, ec);
                const int64_t mtimeNs = ec ? existing->modifiedTimeNs : fileTimeToNs(ft);
                std::string ext = FileClassifier::toLowerAscii(p.extension().string());
                if (!ext.empty() && ext.front() == '.') ext.erase(ext.begin());
                repo_.renameMediaPath(existing->id,
                                      normPath,
                                      FileClassifier::normalizePath(p.parent_path()),
                                      p.filename().string(),
                                      ext,
                                      mtimeNs);
                repo_.refreshFolderItemCount(ev.folderId);
                notifyChanged();
                return;
            }
        }

        const std::filesystem::path p(normPath);
        std::error_code ec;
        if (!std::filesystem::is_regular_file(p, ec) || ec) {
            return;
        }
        const MediaType mt = FileClassifier::classifyExtension(p.extension().string());
        if (mt == MediaType::Unknown) {
            return;
        }

        const auto sz = std::filesystem::file_size(p, ec);
        const auto ft = std::filesystem::last_write_time(p, ec);
        if (ec) {
            return;
        }

        MediaItem item;
        if (auto existing = repo_.getMediaByPath(normPath)) {
            item = *existing;
        }
        item.folderId = ev.folderId;
        item.path = normPath;
        item.parentDir = FileClassifier::normalizePath(p.parent_path());
        item.name = p.filename().string();
        item.ext = FileClassifier::toLowerAscii(p.extension().string());
        if (!item.ext.empty() && item.ext.front() == '.') item.ext.erase(item.ext.begin());
        item.mediaType = mt;
        item.sizeBytes = static_cast<int64_t>(sz);
        item.modifiedTimeNs = fileTimeToNs(ft);
        if (item.dateTakenMs == 0) {
            item.dateTakenMs = fileTimeToMs(ft);
        }
        item.indexedAtMs = nowEpochMs();

        repo_.upsertMediaItem(item);
        repo_.refreshFolderItemCount(ev.folderId);
        notifyChanged();
    });
}

void Indexer::setOnIndexChanged(ChangeCallback cb) {
    std::lock_guard<std::mutex> lock(cbMutex_);
    onIndexChanged_ = std::move(cb);
}

void Indexer::notifyChanged() {
    ChangeCallback cb;
    {
        std::lock_guard<std::mutex> lock(cbMutex_);
        cb = onIndexChanged_;
    }
    if (cb) {
        cb();
    }
}

void Indexer::waitForBackgroundWork() {
    pool_.waitIdle();
}

} // namespace fg
