#include "fg/platform.hpp"
#include "fg/file_classifier.hpp"
#include "fg/logger.hpp"

#include <windows.h>
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace fg {

namespace {

std::wstring utf8ToWide(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), len);
    return out;
}

std::string wideToUtf8(const wchar_t* wide, int wcharCount) {
    if (!wide || wcharCount <= 0) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, wide, wcharCount, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, wcharCount, out.data(), len, nullptr, nullptr);
    return out;
}

class Win32FileWatcher final : public IFileWatcher {
public:
    ~Win32FileWatcher() override {
        unwatchAll();
    }

    bool watchFolder(int64_t folderId, const std::string& path, bool recursive) override {
        unwatchFolder(folderId);

        const std::wstring wPath = utf8ToWide(path);
        HANDLE dirHandle = CreateFileW(
            wPath.c_str(),
            FILE_LIST_DIRECTORY,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
            nullptr);

        if (dirHandle == INVALID_HANDLE_VALUE) {
            FG_LOG_WARN("win32_watcher", "Failed to open folder for ReadDirectoryChangesW: " + path);
            return false;
        }

        HANDLE stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stopEvent) {
            CloseHandle(dirHandle);
            return false;
        }

        auto ctx = std::make_unique<WatchContext>();
        ctx->folderId = folderId;
        ctx->rootPath = path;
        ctx->recursive = recursive;
        ctx->dirHandle = dirHandle;
        ctx->stopEvent = stopEvent;
        ctx->thread = std::thread([this, raw = ctx.get()]() {
            watchLoop(raw);
        });

        std::lock_guard<std::mutex> lock(mutex_);
        watchers_.emplace(folderId, std::move(ctx));
        return true;
    }

    void unwatchFolder(int64_t folderId) override {
        std::unique_ptr<WatchContext> ctx;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            auto it = watchers_.find(folderId);
            if (it == watchers_.end()) return;
            ctx = std::move(it->second);
            watchers_.erase(it);
        }
        stopContext(ctx.get());
    }

    void unwatchAll() override {
        std::unordered_map<int64_t, std::unique_ptr<WatchContext>> copy;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            copy.swap(watchers_);
        }
        for (auto& [id, ctx] : copy) {
            stopContext(ctx.get());
        }
    }

    void setCallback(EventCallback cb) override {
        std::lock_guard<std::mutex> lock(cbMutex_);
        callback_ = std::move(cb);
    }

private:
    struct WatchContext {
        int64_t folderId = 0;
        std::string rootPath;
        bool recursive = true;
        HANDLE dirHandle = INVALID_HANDLE_VALUE;
        HANDLE stopEvent = nullptr;
        std::atomic<bool> stopping{false};
        std::thread thread;
    };

    void stopContext(WatchContext* ctx) {
        if (!ctx) return;
        ctx->stopping.store(true);
        if (ctx->stopEvent) {
            SetEvent(ctx->stopEvent);
        }
        if (ctx->dirHandle != INVALID_HANDLE_VALUE) {
            CancelIoEx(ctx->dirHandle, nullptr);
        }
        if (ctx->thread.joinable()) {
            ctx->thread.join();
        }
        if (ctx->dirHandle != INVALID_HANDLE_VALUE) {
            CloseHandle(ctx->dirHandle);
            ctx->dirHandle = INVALID_HANDLE_VALUE;
        }
        if (ctx->stopEvent) {
            CloseHandle(ctx->stopEvent);
            ctx->stopEvent = nullptr;
        }
    }

    void emitEvent(const FileWatchEvent& ev) {
        EventCallback cb;
        {
            std::lock_guard<std::mutex> lock(cbMutex_);
            cb = callback_;
        }
        if (cb) {
            cb(ev);
        }
    }

    void watchLoop(WatchContext* ctx) {
        constexpr DWORD kBufSize = 64 * 1024;
        std::vector<BYTE> buffer(kBufSize);
        HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!ioEvent) return;

        std::string pendingOldRename;

        while (!ctx->stopping.load()) {
            OVERLAPPED ov{};
            ov.hEvent = ioEvent;
            ResetEvent(ioEvent);

            DWORD bytesReturned = 0;
            const BOOL ok = ReadDirectoryChangesW(
                ctx->dirHandle,
                buffer.data(),
                kBufSize,
                ctx->recursive ? TRUE : FALSE,
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                    FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_LAST_WRITE,
                &bytesReturned,
                &ov,
                nullptr);

            if (!ok) {
                break;
            }

            HANDLE handles[2] = {ctx->stopEvent, ioEvent};
            const DWORD waitRes = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
            if (waitRes == WAIT_OBJECT_0 || ctx->stopping.load()) {
                break;
            }
            if (waitRes != WAIT_OBJECT_0 + 1) {
                break;
            }

            if (!GetOverlappedResult(ctx->dirHandle, &ov, &bytesReturned, FALSE)) {
                if (GetLastError() == ERROR_OPERATION_ABORTED) break;
                continue;
            }
            if (bytesReturned == 0) {
                // Buffer overflow -> emit root rescan hint via Modified on root
                continue;
            }

            BYTE* ptr = buffer.data();
            while (true) {
                auto* fni = reinterpret_cast<FILE_NOTIFY_INFORMATION*>(ptr);
                const std::string rel = wideToUtf8(
                    fni->FileName,
                    static_cast<int>(fni->FileNameLength / sizeof(wchar_t)));
                const std::string fullPath = FileClassifier::normalizePath(
                    std::filesystem::path(ctx->rootPath) / std::filesystem::u8path(rel));

                FileWatchEvent ev;
                ev.folderId = ctx->folderId;
                ev.path = fullPath;

                switch (fni->Action) {
                    case FILE_ACTION_ADDED:
                        ev.action = FileWatchAction::Added;
                        emitEvent(ev);
                        break;
                    case FILE_ACTION_MODIFIED:
                        ev.action = FileWatchAction::Modified;
                        emitEvent(ev);
                        break;
                    case FILE_ACTION_REMOVED:
                        ev.action = FileWatchAction::Removed;
                        emitEvent(ev);
                        break;
                    case FILE_ACTION_RENAMED_OLD_NAME:
                        pendingOldRename = fullPath;
                        break;
                    case FILE_ACTION_RENAMED_NEW_NAME:
                        ev.action = FileWatchAction::Renamed;
                        ev.oldPath = pendingOldRename;
                        pendingOldRename.clear();
                        emitEvent(ev);
                        break;
                    default:
                        break;
                }

                if (fni->NextEntryOffset == 0) break;
                ptr += fni->NextEntryOffset;
            }
        }

        CloseHandle(ioEvent);
    }

    std::mutex mutex_;
    std::unordered_map<int64_t, std::unique_ptr<WatchContext>> watchers_;
    std::mutex cbMutex_;
    EventCallback callback_;
};

} // namespace

std::unique_ptr<IFileWatcher> createPlatformFileWatcher() {
    return std::make_unique<Win32FileWatcher>();
}

} // namespace fg
