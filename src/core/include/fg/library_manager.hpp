#pragma once

#include "fg/media_repository.hpp"
#include "fg/platform.hpp"
#include "fg/types.hpp"

#include <memory>
#include <string>
#include <vector>

namespace fg {

class LibraryManager {
public:
    LibraryManager(MediaRepository& repo,
                   std::shared_ptr<IDriveStatusProvider> driveStatusProvider = nullptr);

    FolderOverlapInfo checkOverlap(const std::string& candidatePath) const;

    AddFolderResult addFolder(const std::string& path, bool includeSubfolders = true);
    std::vector<AddFolderResult> addMultipleFolders(const std::vector<std::string>& paths,
                                                    bool includeSubfolders = true);

    // Resolves duplicate/parent/child overlap by merging overlapping folders cleanly
    AddFolderResult addFolderWithMerge(const std::string& path, bool includeSubfolders = true);

    bool setIncludeSubfolders(int64_t folderId, bool include);
    bool setEnabled(int64_t folderId, bool enabled);

    // Removes folder from gallery (leaves files on disk untouched) and stores persistent Undo record
    bool removeFolder(int64_t folderId);
    std::optional<LibraryFolder> undoLastRemoveFolder();
    bool hasUndoableRemoveFolder() const;

    std::vector<LibraryFolder> listFolders(bool includeRemoved = false) const;
    std::optional<LibraryFolder> getFolder(int64_t folderId) const;
    void refreshAllStatuses();
    bool isEmpty() const;

private:
    MediaRepository& repo_;
    std::shared_ptr<IDriveStatusProvider> driveStatusProvider_;
};

} // namespace fg
