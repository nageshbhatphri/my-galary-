#pragma once

#include "fg/library_manager.hpp"
#include "fg/media_repository.hpp"
#include "fg/platform.hpp"
#include "fg/thread_pool.hpp"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

namespace fg {

class Indexer {
public:
    using ChangeCallback = std::function<void()>;

    Indexer(MediaRepository& repo,
            LibraryManager& libraryManager,
            ThreadPool& pool,
            std::unique_ptr<IFileWatcher> watcher = nullptr);
    ~Indexer();

    // Instant startup: returns cached SQLite snapshot immediately without touching disk
    IndexStats hydrateInstantStartup();

    // Background silent reconciliation for enabled & online folders
    void reconcileAllAsync();
    void reconcileFolderAsync(int64_t folderId);
    void fullScanFolderAsync(int64_t folderId);

    // Synchronous versions for deterministic testing and worker execution
    ReconcileReport reconcileFolderSync(int64_t folderId);
    ReconcileReport fullScanFolderSync(int64_t folderId);

    // Live watching (ReadDirectoryChangesW on Windows, polling watcher on POSIX)
    void startWatching();
    void stopWatching();
    void syncWatchers();

    void setOnIndexChanged(ChangeCallback cb);
    bool isScanning() const { return activeScans_.load() > 0; }
    void waitForBackgroundWork();

private:
    ReconcileReport scanAndReconcileImpl(int64_t folderId, bool isFullScan);
    void handleWatchEvent(const FileWatchEvent& ev);
    void notifyChanged();

    MediaRepository& repo_;
    LibraryManager& libraryManager_;
    ThreadPool& pool_;
    std::unique_ptr<IFileWatcher> watcher_;
    std::atomic<int> activeScans_{0};
    std::mutex cbMutex_;
    ChangeCallback onIndexChanged_;
};

} // namespace fg
