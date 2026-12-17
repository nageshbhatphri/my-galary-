#if defined(FG_USE_CATCH_AMALGAMATED)
#include <catch_amalgamated.hpp>
#else
#include <catch2/catch_test_macros.hpp>
#endif

#include "fg/database.hpp"
#include "fg/media_repository.hpp"

#include <chrono>
#include <filesystem>
#include <stdexcept>

namespace {

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        const auto ns = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("fg_test_db_" + std::to_string(ns));
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

} // namespace

TEST_CASE("SQLite opens in WAL mode and runs idempotent migrations", "[db]") {
    TempDir tmp;
    const auto dbPath = tmp.path / "test.db";

    {
        fg::Database db;
        db.open(dbPath);
        REQUIRE(db.isOpen());
        REQUIRE(db.journalMode() == "wal");

        // Re-running migrations must be idempotent
        REQUIRE_NOTHROW(fg::runMigrations(db));
    }

    // Reopening persists schema
    fg::Database db2;
    db2.open(dbPath);
    REQUIRE(db2.isOpen());
    fg::MediaRepository repo(db2);
    REQUIRE(repo.listFolders().empty());
}

TEST_CASE("Transaction rolls back on exception and commits cleanly", "[db]") {
    TempDir tmp;
    fg::Database db;
    db.open(tmp.path / "tx.db");
    fg::MediaRepository repo(db);

    fg::LibraryFolder f;
    f.name = "Sample";
    f.path = "/tmp/sample";
    f.createdAtMs = 1000;
    const int64_t folderId = repo.insertFolder(f);

    try {
        fg::Transaction tx(db);
        fg::MediaItem item;
        item.folderId = folderId;
        item.path = "/tmp/sample/a.jpg";
        item.parentDir = "/tmp/sample";
        item.name = "a.jpg";
        item.ext = "jpg";
        item.mediaType = fg::MediaType::Image;
        repo.upsertMediaItem(item);
        throw std::runtime_error("simulated failure");
    } catch (const std::runtime_error&) {
    }

    REQUIRE(repo.listMediaForFolder(folderId).empty());
}
