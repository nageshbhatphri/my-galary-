#include "fg/library_manager.hpp"
#include "fg/file_classifier.hpp"
#include "fg/logger.hpp"

#include <chrono>
#include <filesystem>
#include <sstream>

namespace fg {

namespace {

int64_t nowEpochMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::string deriveFolderName(const std::string& normalizedPath) {
    std::filesystem::path p(normalizedPath);
    std::string name = p.filename().string();
    if (name.empty()) {
        name = normalizedPath;
    }
    return name;
}

// Minimal deterministic serialization for undo folder restoration (no external JSON dep required)
// Format: folderId|nameLen:name|pathLen:path|includeSub|enabled|status|itemCount|lastScan|createdAt
std::string serializeFolderUndo(const LibraryFolder& f) {
    std::ostringstream oss;
    oss << f.id << '|'
        << f.name.size() << ':' << f.name << '|'
        << f.path.size() << ':' << f.path << '|'
        << (f.includeSubfolders ? 1 : 0) << '|'
        << (f.enabled ? 1 : 0) << '|'
        << static_cast<int>(f.status) << '|'
        << f.itemCount << '|'
        << f.lastScanAtMs << '|'
        << f.createdAtMs;
    return oss.str();
}

bool deserializeFolderUndo(const std::string& payload, LibraryFolder& out) {
    size_t pos = 0;
    auto readUntil = [&](char delim, std::string& token) -> bool {
        size_t next = payload.find(delim, pos);
        if (next == std::string::npos) return false;
        token = payload.substr(pos, next - pos);
        pos = next + 1;
        return true;
    };
    auto readLenPrefixed = [&](std::string& val) -> bool {
        std::string lenStr;
        if (!readUntil(':', lenStr)) return false;
        size_t len = 0;
        try {
            len = std::stoull(lenStr);
        } catch (...) {
            return false;
        }
        if (pos + len > payload.size()) return false;
        val = payload.substr(pos, len);
        pos += len;
        if (pos < payload.size() && payload[pos] == '|') {
            ++pos;
        }
        return true;
    };

    try {
        std::string tok;
        if (!readUntil('|', tok)) return false;
        out.id = std::stoll(tok);
        if (!readLenPrefixed(out.name)) return false;
        if (!readLenPrefixed(out.path)) return false;
        if (!readUntil('|', tok)) return false;
        out.includeSubfolders = (tok == "1");
        if (!readUntil('|', tok)) return false;
        out.enabled = (tok == "1");
        if (!readUntil('|', tok)) return false;
        out.status = static_cast<FolderStatus>(std::stoi(tok));
        if (!readUntil('|', tok)) return false;
        out.itemCount = std::stoll(tok);
        if (!readUntil('|', tok)) return false;
        out.lastScanAtMs = std::stoll(tok);
        out.createdAtMs = std::stoll(payload.substr(pos));
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

LibraryManager::LibraryManager(MediaRepository& repo,
                               std::shared_ptr<IDriveStatusProvider> driveStatusProvider)
    : repo_(repo),
      driveStatusProvider_(driveStatusProvider
                               ? std::move(driveStatusProvider)
                               : std::shared_ptr<IDriveStatusProvider>(createPlatformDriveStatusProvider())) {}

FolderOverlapInfo LibraryManager::checkOverlap(const std::string& candidatePath) const {
    FolderOverlapInfo info;
    const std::string norm = FileClassifier::normalizePath(candidatePath);
    if (norm.empty()) return info;

    const auto existing = repo_.listFolders(false);
    for (const auto& f : existing) {
        if (FileClassifier::pathsEqual(norm, f.path)) {
            info.kind = OverlapKind::Duplicate;
            info.conflictingFolders = {f};
            info.message = "Folder is already in your library: " + f.path;
            return info;
        }
    }

    for (const auto& f : existing) {
        if (f.includeSubfolders && FileClassifier::isSubpathOf(norm, f.path)) {
            info.kind = OverlapKind::ChildOfExisting;
            info.conflictingFolders.push_back(f);
        } else if (FileClassifier::isSubpathOf(f.path, norm)) {
            info.kind = OverlapKind::ParentOfExisting;
            info.conflictingFolders.push_back(f);
        }
    }

    if (info.kind == OverlapKind::ChildOfExisting) {
        info.message = "This folder is already covered by parent library folder \"" +
                       info.conflictingFolders.front().name + "\". Merge into it?";
    } else if (info.kind == OverlapKind::ParentOfExisting) {
        info.message = "This folder contains " + std::to_string(info.conflictingFolders.size()) +
                       " existing library folder(s). Merge them into this parent folder?";
    }
    return info;
}

AddFolderResult LibraryManager::addFolder(const std::string& path, bool includeSubfolders) {
    AddFolderResult res;
    const std::string norm = FileClassifier::normalizePath(path);
    if (norm.empty()) {
        res.errorMessage = "Folder path is empty.";
        return res;
    }

    const FolderStatus st = driveStatusProvider_->checkFolderStatus(norm);
    if (st == FolderStatus::Missing) {
        res.errorMessage = "Folder does not exist: " + norm;
        return res;
    }

    res.overlap = checkOverlap(norm);
    if (res.overlap.kind != OverlapKind::None) {
        res.errorMessage = res.overlap.message;
        return res;
    }

    LibraryFolder f;
    f.name = deriveFolderName(norm);
    f.path = norm;
    f.includeSubfolders = includeSubfolders;
    f.enabled = true;
    f.removedFromGallery = false;
    f.status = st;
    f.createdAtMs = nowEpochMs();

    res.folderId = repo_.insertFolder(f);
    res.added = true;
    FG_LOG_INFO("library", "Added library folder: " + norm);
    return res;
}

std::vector<AddFolderResult> LibraryManager::addMultipleFolders(const std::vector<std::string>& paths,
                                                                  bool includeSubfolders) {
    std::vector<AddFolderResult> results;
    results.reserve(paths.size());
    for (const auto& p : paths) {
        results.push_back(addFolder(p, includeSubfolders));
    }
    return results;
}

AddFolderResult LibraryManager::addFolderWithMerge(const std::string& path, bool includeSubfolders) {
    AddFolderResult res;
    const std::string norm = FileClassifier::normalizePath(path);
    if (norm.empty()) {
        res.errorMessage = "Folder path is empty.";
        return res;
    }

    const FolderStatus st = driveStatusProvider_->checkFolderStatus(norm);
    if (st == FolderStatus::Missing) {
        res.errorMessage = "Folder does not exist: " + norm;
        return res;
    }

    res.overlap = checkOverlap(norm);
    if (res.overlap.kind == OverlapKind::None) {
        return addFolder(norm, includeSubfolders);
    }

    if (res.overlap.kind == OverlapKind::Duplicate) {
        res.folderId = res.overlap.conflictingFolders.front().id;
        res.added = false;
        res.errorMessage = res.overlap.message;
        return res;
    }

    if (res.overlap.kind == OverlapKind::ChildOfExisting) {
        // Parent already includes subfolders -> keep parent as canonical folder
        const auto& parent = res.overlap.conflictingFolders.front();
        res.folderId = parent.id;
        res.added = true;
        FG_LOG_INFO("library", "Merged child folder " + norm + " into existing parent " + parent.path);
        return res;
    }

    // OverlapKind::ParentOfExisting -> insert parent, reassign existing child items, remove child folders
    LibraryFolder parentFolder;
    parentFolder.name = deriveFolderName(norm);
    parentFolder.path = norm;
    parentFolder.includeSubfolders = true;
    parentFolder.enabled = true;
    parentFolder.removedFromGallery = false;
    parentFolder.status = st;
    parentFolder.createdAtMs = nowEpochMs();

    const int64_t newParentId = repo_.insertFolder(parentFolder);
    for (const auto& child : res.overlap.conflictingFolders) {
        auto childItems = repo_.listMediaForFolder(child.id);
        for (auto& item : childItems) {
            item.folderId = newParentId;
        }
        repo_.upsertMediaBatch(childItems);
        repo_.deleteFolder(child.id);
    }
    repo_.refreshFolderItemCount(newParentId);

    res.folderId = newParentId;
    res.added = true;
    FG_LOG_INFO("library", "Merged " + std::to_string(res.overlap.conflictingFolders.size()) +
                               " child folder(s) into new parent " + norm);
    return res;
}

bool LibraryManager::setIncludeSubfolders(int64_t folderId, bool include) {
    auto f = repo_.getFolderById(folderId);
    if (!f) return false;
    repo_.updateFolderIncludeSubfolders(folderId, include);
    repo_.refreshFolderItemCount(folderId);
    FG_LOG_INFO("library", "Updated include_subfolders=" + std::string(include ? "true" : "false") +
                               " for folder id=" + std::to_string(folderId));
    return true;
}

bool LibraryManager::setEnabled(int64_t folderId, bool enabled) {
    auto f = repo_.getFolderById(folderId);
    if (!f) return false;
    repo_.updateFolderEnabled(folderId, enabled);
    FG_LOG_INFO("library", "Updated enabled=" + std::string(enabled ? "true" : "false") +
                               " for folder id=" + std::to_string(folderId));
    return true;
}

bool LibraryManager::removeFolder(int64_t folderId) {
    auto f = repo_.getFolderById(folderId);
    if (!f) return false;

    repo_.pushUndoAction("remove_folder", serializeFolderUndo(*f), nowEpochMs());
    repo_.deleteFolder(folderId);
    FG_LOG_INFO("library", "Removed folder from gallery (files on disk untouched): " + f->path);
    return true;
}

std::optional<LibraryFolder> LibraryManager::undoLastRemoveFolder() {
    auto entry = repo_.peekLatestUndoAction("remove_folder");
    if (!entry) return std::nullopt;

    LibraryFolder restored;
    if (!deserializeFolderUndo(entry->second.second, restored)) {
        repo_.deleteUndoAction(entry->first);
        return std::nullopt;
    }

    // Check if path was already re-added before undoing
    if (repo_.getFolderByPath(restored.path).has_value()) {
        repo_.deleteUndoAction(entry->first);
        return repo_.getFolderByPath(restored.path);
    }

    restored.status = driveStatusProvider_->checkFolderStatus(restored.path);
    restored.id = repo_.insertFolder(restored);
    repo_.deleteUndoAction(entry->first);

    FG_LOG_INFO("library", "Undid folder removal, restored: " + restored.path);
    return repo_.getFolderById(restored.id);
}

bool LibraryManager::hasUndoableRemoveFolder() const {
    return repo_.peekLatestUndoAction("remove_folder").has_value();
}

std::vector<LibraryFolder> LibraryManager::listFolders(bool includeRemoved) const {
    return repo_.listFolders(includeRemoved);
}

std::optional<LibraryFolder> LibraryManager::getFolder(int64_t folderId) const {
    return repo_.getFolderById(folderId);
}

void LibraryManager::refreshAllStatuses() {
    auto folders = repo_.listFolders(true);
    for (const auto& f : folders) {
        const FolderStatus st = driveStatusProvider_->checkFolderStatus(f.path);
        if (st != f.status) {
            repo_.updateFolderStatus(f.id, st);
            FG_LOG_INFO("library", "Folder status changed for " + f.path + " -> " +
                                       std::to_string(static_cast<int>(st)));
        }
    }
}

bool LibraryManager::isEmpty() const {
    return repo_.listFolders(false).empty();
}

} // namespace fg
