#include "fg/platform.hpp"
#include "fg/file_classifier.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace fg {

namespace {

// Lightweight polling watcher for POSIX/test hosts where ReadDirectoryChangesW is unavailable
class PosixFileWatcher final : public IFileWatcher {
public:
    PosixFileWatcher() {
        worker_ = std::thread([this]() { pollLoop(); });
    }

    ~PosixFileWatcher() override {
        stopping_.store(true);
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    bool watchFolder(int64_t folderId, const std::string& path, bool recursive) override {
        std::lock_guard<std::mutex> lock(mutex_);
        WatchEntry entry;
        entry.folderId = folderId;
        entry.path = path;
        entry.recursive = recursive;
        entry.snapshot = takeSnapshot(path, recursive);
        entries_[folderId] = std::move(entry);
        return true;
    }

    void unwatchFolder(int64_t folderId) override {
        std::lock_guard<std::mutex> lock(mutex_);
        entries_.erase(folderId);
    }

    void unwatchAll() override {
        std::lock_guard<std::mutex> lock(mutex_);
        entries_.clear();
    }

    void setCallback(EventCallback cb) override {
        std::lock_guard<std::mutex> lock(cbMutex_);
        callback_ = std::move(cb);
    }

private:
    struct WatchEntry {
        int64_t folderId = 0;
        std::string path;
        bool recursive = true;
        std::unordered_map<std::string, int64_t> snapshot;
    };

    static std::unordered_map<std::string, int64_t> takeSnapshot(const std::string& root, bool recursive) {
        std::unordered_map<std::string, int64_t> snap;
        std::error_code ec;
        if (!std::filesystem::exists(root, ec)) return snap;

        auto addFile = [&](const std::filesystem::directory_entry& de) {
            std::error_code fec;
            if (!de.is_regular_file(fec) || fec) return;
            const auto ft = de.last_write_time(fec);
            if (fec) return;
            snap.emplace(FileClassifier::normalizePath(de.path()), ft.time_since_epoch().count());
        };

        if (recursive) {
            for (std::filesystem::recursive_directory_iterator it(
                     root, std::filesystem::directory_options::skip_permission_denied, ec),
                 end;
                 it != end && !ec; it.increment(ec)) {
                addFile(*it);
            }
        } else {
            for (std::filesystem::directory_iterator it(
                     root, std::filesystem::directory_options::skip_permission_denied, ec),
                 end;
                 it != end && !ec; it.increment(ec)) {
                addFile(*it);
            }
        }
        return snap;
    }

    void pollLoop() {
        while (!stopping_.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            std::vector<FileWatchEvent> events;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                for (auto& [id, entry] : entries_) {
                    auto next = takeSnapshot(entry.path, entry.recursive);
                    for (const auto& [p, ts] : next) {
                        auto it = entry.snapshot.find(p);
                        if (it == entry.snapshot.end()) {
                            events.push_back(FileWatchEvent{id, FileWatchAction::Added, p, {}});
                        } else if (it->second != ts) {
                            events.push_back(FileWatchEvent{id, FileWatchAction::Modified, p, {}});
                        }
                    }
                    for (const auto& [p, ts] : entry.snapshot) {
                        if (!next.contains(p)) {
                            events.push_back(FileWatchEvent{id, FileWatchAction::Removed, p, {}});
                        }
                    }
                    entry.snapshot = std::move(next);
                }
            }

            if (!events.empty()) {
                EventCallback cb;
                {
                    std::lock_guard<std::mutex> lock(cbMutex_);
                    cb = callback_;
                }
                if (cb) {
                    for (const auto& ev : events) cb(ev);
                }
            }
        }
    }

    std::atomic<bool> stopping_{false};
    std::mutex mutex_;
    std::unordered_map<int64_t, WatchEntry> entries_;
    std::mutex cbMutex_;
    EventCallback callback_;
    std::thread worker_;
};

} // namespace

std::unique_ptr<IFileWatcher> createPlatformFileWatcher() {
    return std::make_unique<PosixFileWatcher>();
}

} // namespace fg
