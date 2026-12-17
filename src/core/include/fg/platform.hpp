#pragma once

#include "fg/types.hpp"

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

namespace fg {

enum class FileWatchAction : int {
    Added = 0,
    Modified = 1,
    Removed = 2,
    Renamed = 3
};

struct FileWatchEvent {
    int64_t folderId = 0;
    FileWatchAction action = FileWatchAction::Modified;
    std::string path;
    std::string oldPath; // Only set for Renamed
};

class IFileWatcher {
public:
    using EventCallback = std::function<void(const FileWatchEvent&)>;

    virtual ~IFileWatcher() = default;
    virtual bool watchFolder(int64_t folderId, const std::string& path, bool recursive) = 0;
    virtual void unwatchFolder(int64_t folderId) = 0;
    virtual void unwatchAll() = 0;
    virtual void setCallback(EventCallback cb) = 0;
};

class IDriveStatusProvider {
public:
    virtual ~IDriveStatusProvider() = default;
    virtual FolderStatus checkFolderStatus(const std::filesystem::path& path) const = 0;
};

std::unique_ptr<IFileWatcher> createPlatformFileWatcher();
std::unique_ptr<IDriveStatusProvider> createPlatformDriveStatusProvider();
void installPlatformCrashHandler(const std::filesystem::path& dumpDir);

} // namespace fg
