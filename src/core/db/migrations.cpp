#include "fg/database.hpp"
#include "fg/logger.hpp"

#include <string>

namespace fg {

void runMigrations(Database& db) {
    Transaction tx(db);

    db.execute(R"SQL(
        CREATE TABLE IF NOT EXISTS schema_migrations (
            version INTEGER PRIMARY KEY,
            applied_at_ms INTEGER NOT NULL
        );
    )SQL");

    int currentVersion = 0;
    {
        auto stmt = db.prepare("SELECT COALESCE(MAX(version), 0) FROM schema_migrations;");
        if (stmt.step()) {
            currentVersion = stmt.columnInt(0);
        }
    }

    if (currentVersion < 1) {
        db.execute(R"SQL(
            CREATE TABLE IF NOT EXISTS library_folders (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL,
                path TEXT NOT NULL UNIQUE,
                include_subfolders INTEGER NOT NULL DEFAULT 1,
                enabled INTEGER NOT NULL DEFAULT 1,
                removed_from_gallery INTEGER NOT NULL DEFAULT 0,
                status INTEGER NOT NULL DEFAULT 0,
                item_count INTEGER NOT NULL DEFAULT 0,
                last_scan_at_ms INTEGER NOT NULL DEFAULT 0,
                created_at_ms INTEGER NOT NULL DEFAULT 0
            );

            CREATE TABLE IF NOT EXISTS media_items (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                folder_id INTEGER NOT NULL REFERENCES library_folders(id) ON DELETE CASCADE,
                path TEXT NOT NULL UNIQUE,
                parent_dir TEXT NOT NULL,
                name TEXT NOT NULL,
                ext TEXT NOT NULL,
                media_type INTEGER NOT NULL DEFAULT 0,
                size_bytes INTEGER NOT NULL DEFAULT 0,
                modified_time_ns INTEGER NOT NULL DEFAULT 0,
                date_taken_ms INTEGER NOT NULL DEFAULT 0,
                duration_ms INTEGER NOT NULL DEFAULT 0,
                width INTEGER NOT NULL DEFAULT 0,
                height INTEGER NOT NULL DEFAULT 0,
                orientation INTEGER NOT NULL DEFAULT 1,
                gps_lat REAL,
                gps_lon REAL,
                location_name TEXT NOT NULL DEFAULT '',
                thumb_path TEXT NOT NULL DEFAULT '',
                thumb_mtime_ns INTEGER NOT NULL DEFAULT 0,
                thumb_size_bytes INTEGER NOT NULL DEFAULT 0,
                rating INTEGER NOT NULL DEFAULT 0,
                favourite INTEGER NOT NULL DEFAULT 0,
                fast_hash TEXT NOT NULL DEFAULT '',
                sha256_hash TEXT NOT NULL DEFAULT '',
                phash INTEGER NOT NULL DEFAULT 0,
                has_phash INTEGER NOT NULL DEFAULT 0,
                burst_group_id INTEGER NOT NULL DEFAULT 0,
                is_locked INTEGER NOT NULL DEFAULT 0,
                deleted_at_ms INTEGER NOT NULL DEFAULT 0,
                indexed_at_ms INTEGER NOT NULL DEFAULT 0
            );

            CREATE INDEX IF NOT EXISTS idx_media_folder_parent
                ON media_items(folder_id, parent_dir);
            CREATE INDEX IF NOT EXISTS idx_media_date_sort
                ON media_items(date_taken_ms DESC, modified_time_ns DESC, id DESC);
            CREATE INDEX IF NOT EXISTS idx_media_type
                ON media_items(media_type);
            CREATE INDEX IF NOT EXISTS idx_media_size_mtime
                ON media_items(size_bytes, modified_time_ns);
            CREATE INDEX IF NOT EXISTS idx_media_fast_hash
                ON media_items(fast_hash) WHERE fast_hash != '';
            CREATE INDEX IF NOT EXISTS idx_media_sha256
                ON media_items(sha256_hash) WHERE sha256_hash != '';
            CREATE INDEX IF NOT EXISTS idx_media_active_flags
                ON media_items(is_locked, deleted_at_ms, favourite);

            CREATE TABLE IF NOT EXISTS tags (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL UNIQUE COLLATE NOCASE
            );

            CREATE TABLE IF NOT EXISTS media_tags (
                media_id INTEGER NOT NULL REFERENCES media_items(id) ON DELETE CASCADE,
                tag_id INTEGER NOT NULL REFERENCES tags(id) ON DELETE CASCADE,
                PRIMARY KEY (media_id, tag_id)
            );

            CREATE TABLE IF NOT EXISTS playlists (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                name TEXT NOT NULL UNIQUE,
                is_system INTEGER NOT NULL DEFAULT 0,
                created_at_ms INTEGER NOT NULL DEFAULT 0
            );

            CREATE TABLE IF NOT EXISTS playlist_items (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                playlist_id INTEGER NOT NULL REFERENCES playlists(id) ON DELETE CASCADE,
                media_id INTEGER NOT NULL REFERENCES media_items(id) ON DELETE CASCADE,
                position INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS undo_history (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                action_type TEXT NOT NULL,
                payload_json TEXT NOT NULL,
                created_at_ms INTEGER NOT NULL
            );

            CREATE TABLE IF NOT EXISTS app_settings (
                key TEXT PRIMARY KEY,
                value TEXT NOT NULL
            );

            INSERT INTO schema_migrations (version, applied_at_ms)
            VALUES (1, CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER));
        )SQL");

        FG_LOG_INFO("db", "Applied schema migration v1");
    }

    if (currentVersion < 2) {
        db.execute(R"SQL(
            ALTER TABLE media_items ADD COLUMN resume_pos_ms INTEGER NOT NULL DEFAULT 0;
            ALTER TABLE media_items ADD COLUMN decode_failed INTEGER NOT NULL DEFAULT 0;

            CREATE INDEX IF NOT EXISTS idx_media_gps
                ON media_items(gps_lat, gps_lon) WHERE gps_lat IS NOT NULL AND gps_lon IS NOT NULL;
            CREATE INDEX IF NOT EXISTS idx_media_name
                ON media_items(name COLLATE NOCASE);

            INSERT INTO schema_migrations (version, applied_at_ms)
            VALUES (2, CAST((julianday('now') - 2440587.5) * 86400000 AS INTEGER));
        )SQL");

        FG_LOG_INFO("db", "Applied schema migration v2");
    }

    tx.commit();
}

} // namespace fg
