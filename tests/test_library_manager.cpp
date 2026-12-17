#if defined(FG_USE_CATCH_AMALGAMATED)
#include <catch_amalgamated.hpp>
#else
#include <catch2/catch_test_macros.hpp>
#endif

#include "fg/database.hpp"
#include "fg/file_classifier.hpp"
#include "fg/library_manager.hpp"
#include "fg/media_repository.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <unordered_map>

namespace {

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        const auto ns = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("fg_test_lib_" + std::to_string(ns));
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

class MockDriveStatusProvider final : public fg::IDriveStatusProvider {
public:
    std::unordered_map<std::string, fg::FolderStatus> overrides;

    fg::FolderStatus checkFolderStatus(const std::filesystem::path& p) const override {
        const std::string norm = fg::FileClassifier::normalizePath(p);
        if (auto it = overrides.find(norm); it != overrides.end()) {
            return it->second;
        }
        std::error_code ec;
        return std::filesystem::is_directory(p, ec) ? fg::FolderStatus::Ok : fg::FolderStatus::Missing;
    }
};

void createSampleFile(const std::filesystem::path& p, const std::string& content = "sample") {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary);
    out << content;
}

} // namespace

TEST_CASE("LibraryManager handles empty state, overlap detection, merge, toggles, and undoable removal", "[library]") {
    TempDir tmp;
    const auto parentDir = tmp.path / "Photos";
    const auto childDir = parentDir / "2026";
    const auto extraDir = tmp.path / "Videos";
    std::filesystem::create_directories(childDir);
    std::filesystem::create_directories(extraDir);
    createSampleFile(parentDir / "top.jpg", "top-image");
    createSampleFile(childDir / "nested.jpg", "nested-image");

    auto statusMock = std::make_shared<MockDriveStatusProvider>();
    fg::Database db;
    db.open(tmp.path / "lib.db");
    fg::MediaRepository repo(db);
    fg::LibraryManager mgr(repo, statusMock);

    REQUIRE(mgr.isEmpty());

    // Add child first, then detect ParentOfExisting overlap and merge
    auto childRes = mgr.addFolder(childDir.string(), true);
    REQUIRE(childRes.added);
    REQUIRE_FALSE(mgr.isEmpty());

    // Seed an item under child folder with favourite=true to ensure merge preserves metadata
    fg::MediaItem childItem;
    childItem.folderId = childRes.folderId;
    childItem.path = fg::FileClassifier::normalizePath(childDir / "nested.jpg");
    childItem.parentDir = fg::FileClassifier::normalizePath(childDir);
    childItem.name = "nested.jpg";
    childItem.ext = "jpg";
    childItem.mediaType = fg::MediaType::Image;
    childItem.favourite = true;
    repo.upsertMediaItem(childItem);

    // Duplicate check
    auto dupRes = mgr.addFolder(childDir.string(), true);
    REQUIRE_FALSE(dupRes.added);
    REQUIRE(dupRes.overlap.kind == fg::OverlapKind::Duplicate);

    // Adding parent warns about ParentOfExisting
    auto parentAttempt = mgr.addFolder(parentDir.string(), true);
    REQUIRE_FALSE(parentAttempt.added);
    REQUIRE(parentAttempt.overlap.kind == fg::OverlapKind::ParentOfExisting);

    // Merging absorbs child folder into parent and preserves child's indexed item
    auto merged = mgr.addFolderWithMerge(parentDir.string(), true);
    REQUIRE(merged.added);
    REQUIRE(mgr.listFolders().size() == 1);
    auto preserved = repo.getMediaByPath(childItem.path);
    REQUIRE(preserved.has_value());
    REQUIRE(preserved->folderId == merged.folderId);
    REQUIRE(preserved->favourite == true);

    // Adding child of existing parent warns ChildOfExisting
    auto childAttempt = mgr.addFolder(childDir.string(), true);
    REQUIRE_FALSE(childAttempt.added);
    REQUIRE(childAttempt.overlap.kind == fg::OverlapKind::ChildOfExisting);

    // Toggle include_subfolders OFF hides nested files from gallery query
    fg::MediaItem topItem;
    topItem.folderId = merged.folderId;
    topItem.path = fg::FileClassifier::normalizePath(parentDir / "top.jpg");
    topItem.parentDir = fg::FileClassifier::normalizePath(parentDir);
    topItem.name = "top.jpg";
    topItem.ext = "jpg";
    topItem.mediaType = fg::MediaType::Image;
    repo.upsertMediaItem(topItem);

    REQUIRE(repo.countGallery({}) == 2);
    REQUIRE(mgr.setIncludeSubfolders(merged.folderId, false));
    REQUIRE(repo.countGallery({}) == 1);
    REQUIRE(mgr.setIncludeSubfolders(merged.folderId, true));
    REQUIRE(repo.countGallery({}) == 2);

    // Toggle enabled OFF hides items everywhere while keeping index
    REQUIRE(mgr.setEnabled(merged.folderId, false));
    REQUIRE(repo.countGallery({}) == 0);
    REQUIRE(repo.listMediaForFolder(merged.folderId).size() == 2);
    REQUIRE(mgr.setEnabled(merged.folderId, true));
    REQUIRE(repo.countGallery({}) == 2);

    // Remove folder leaves files on disk untouched, and Undo restores folder
    REQUIRE(mgr.removeFolder(merged.folderId));
    REQUIRE(mgr.isEmpty());
    REQUIRE(std::filesystem::exists(parentDir / "top.jpg"));
    REQUIRE(mgr.hasUndoableRemoveFolder());

    auto undone = mgr.undoLastRemoveFolder();
    REQUIRE(undone.has_value());
    REQUIRE(mgr.listFolders().size() == 1);
    REQUIRE_FALSE(mgr.hasUndoableRemoveFolder());

    // Offline drive marks folder Offline while keeping index
    statusMock->overrides[fg::FileClassifier::normalizePath(parentDir)] = fg::FolderStatus::Offline;
    mgr.refreshAllStatuses();
    auto offlineFolder = mgr.getFolder(undone->id);
    REQUIRE(offlineFolder.has_value());
    REQUIRE(offlineFolder->status == fg::FolderStatus::Offline);

    // Multiple folder add
    auto multi = mgr.addMultipleFolders({extraDir.string(), parentDir.string()}, true);
    REQUIRE(multi.size() == 2);
    REQUIRE(multi[0].added == true);
    REQUIRE(multi[1].added == false); // duplicate rejected cleanly
}
