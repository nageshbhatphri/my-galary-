#if defined(FG_USE_CATCH_AMALGAMATED)
#include <catch_amalgamated.hpp>
#else
#include <catch2/catch_test_macros.hpp>
#endif

#include "fg/database.hpp"
#include "fg/file_classifier.hpp"
#include "fg/indexer.hpp"
#include "fg/library_manager.hpp"
#include "fg/media_repository.hpp"
#include "fg/thread_pool.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

namespace {

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        const auto ns = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("fg_test_idx_" + std::to_string(ns));
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void writeFile(const std::filesystem::path& p, const std::string& data) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out << data;
}

} // namespace

TEST_CASE("Indexer scans sample formats, hydrates instant startup, and reconciles renames/edits/deletes", "[indexer]") {
    TempDir tmp;
    const auto mediaDir = tmp.path / "SampleMedia";
    const auto dbPath = tmp.path / "gallery.db";

    writeFile(mediaDir / "photo1.jpg", "fake-jpeg-bytes-123456");
    writeFile(mediaDir / "sub" / "raw_shot.cr3", "fake-cr3-bytes-987654");
    writeFile(mediaDir / "clip.mp4", "fake-mp4-video-data");
    writeFile(mediaDir / "track.mp3", "fake-mp3-audio-data");
    writeFile(mediaDir / "corrupt.heic", ""); // 0-byte corrupt placeholder file
    writeFile(mediaDir / "notes.txt", "ignore non-media");

    int64_t folderId = 0;

    // Session 1: Add folder and run full initial scan
    {
        fg::Database db;
        db.open(dbPath);
        fg::MediaRepository repo(db);
        fg::ThreadPool pool(2);
        fg::LibraryManager mgr(repo);
        fg::Indexer indexer(repo, mgr, pool);

        auto addRes = mgr.addFolder(mediaDir.string(), true);
        REQUIRE(addRes.added);
        folderId = addRes.folderId;

        const auto report = indexer.fullScanFolderSync(folderId);
        REQUIRE(report.added == 5); // 4 valid + 1 corrupt heic; notes.txt ignored

        // Audio must never mix into default Pictures query
        fg::GalleryQueryOptions picsOpts;
        REQUIRE(repo.countGallery(picsOpts) == 4);

        fg::GalleryQueryOptions audioOpts;
        audioOpts.includeImages = false;
        audioOpts.includeVideos = false;
        audioOpts.includeAudio = true;
        REQUIRE(repo.countGallery(audioOpts) == 1);

        // Mark photo1.jpg as favourite and rating=5 so we can verify rename preservation
        auto p1 = repo.getMediaByPath(fg::FileClassifier::normalizePath(mediaDir / "photo1.jpg"));
        REQUIRE(p1.has_value());
        db.execute("UPDATE media_items SET rating = 5, favourite = 1 WHERE id = " + std::to_string(p1->id) + ";");
    }

    // Mutate disk files while app is closed
    std::filesystem::rename(mediaDir / "photo1.jpg", mediaDir / "sub" / "photo1_renamed.jpg");
    std::filesystem::remove(mediaDir / "corrupt.heic");
    writeFile(mediaDir / "clip.mp4", "fake-mp4-video-data-modified-longer");
    writeFile(mediaDir / "new_shot.avif", "brand-new-avif-file");

    // Session 2: Instant startup reads SQLite immediately, then background reconcile detects disk diff
    {
        fg::Database db;
        db.open(dbPath);
        fg::MediaRepository repo(db);
        fg::ThreadPool pool(2);
        fg::LibraryManager mgr(repo);
        fg::Indexer indexer(repo, mgr, pool);

        // Instant startup MUST see previous 5 indexed items immediately before scanning
        const auto startupStats = indexer.hydrateInstantStartup();
        REQUIRE(startupStats.totalItems == 5);
        REQUIRE(startupStats.imageCount == 3);
        REQUIRE(startupStats.videoCount == 1);
        REQUIRE(startupStats.audioCount == 1);

        // Silent background reconciliation detects rename, modify, delete, and add
        const auto rec = indexer.reconcileFolderSync(folderId);
        REQUIRE(rec.renamed == 1);
        REQUIRE(rec.updated == 1);
        REQUIRE(rec.deleted == 1);
        REQUIRE(rec.added == 1);

        // Rating & favourite survived the offline rename!
        auto renamedItem = repo.getMediaByPath(
            fg::FileClassifier::normalizePath(mediaDir / "sub" / "photo1_renamed.jpg"));
        REQUIRE(renamedItem.has_value());
        REQUIRE(renamedItem->rating == 5);
        REQUIRE(renamedItem->favourite == true);

        // Live watcher detects runtime file creation
        indexer.startWatching();
        writeFile(mediaDir / "live_added.png", "live-png-bytes");

        bool appeared = false;
        for (int attempt = 0; attempt < 25; ++attempt) {
            std::this_thread::sleep_for(std::chrono::milliseconds(80));
            indexer.waitForBackgroundWork();
            if (repo.getMediaByPath(fg::FileClassifier::normalizePath(mediaDir / "live_added.png")).has_value()) {
                appeared = true;
                break;
            }
        }
        REQUIRE(appeared);
        indexer.stopWatching();
    }
}
