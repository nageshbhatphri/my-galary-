# Changelog

All notable changes to **Folder Gallery** are documented in this file.
Versioning follows `MAJOR.MINOR.PATCH` driven from `CMakeLists.txt`.

## [0.3.2] - Reliable In-Browser ZIP Download Fix (2026-12-17)
### Fixed
- Bundled `FolderGallery-cpp-v0.3.2.zip` directly in-app as a verified binary `Blob` download so Cloud Run / iframe proxy redirects never corrupt the downloaded `.zip` archive with HTML.

## [0.3.1] - C++20 Download & Run Portal (2026-12-17)
### Added
- Packaged the complete C++20 / Qt 6 source tree, vendored SQLite + Catch2, Windows `.exe` build script, and Inno Setup installer into `FolderGallery-cpp-v0.3.1.zip` for 1-click download from the Preview pane.
- Added interactive Windows `.exe` / GitHub Actions / C++20 test runner guide in `src/App.tsx`.

## [0.3.0] - Phase 3: Photo Viewer & Video Player (2026-12-17)
### Added
- Full-screen `PhotoViewer.qml` with arrow navigation, cursor zoom/pan, slideshow, rotation, EXIF/GPS info panel, filmstrip, and "Open with default app" fallback.
- Black-canvas `VideoPlayer.qml` with gradient-ring Play/Pause, `-10s`/`+30s`, shuffle, repeat (off/all/one), hover seekbar thumbnail preview, subtitles (`.srt`/`.vtt` + embedded), speed (`0.25x`–`2x`), audio track, rotate, fit/zoom, save frame as photo, Open in Explorer, always-on-top mini player, 3s auto-hiding controls/cursor, keyboard shortcuts, and persisted volume & resume position.

## [0.2.0] - Phase 2: Thumbnails, One UI Grid, Albums & Themes (2026-12-17)
### Added
- `MetadataExtractor` (EXIF orientation, date taken, GPS, camera specs, PNG/WebP/GIF/BMP/PSD headers), `Hasher` (fast hash, SHA-256, 64-bit DCT perceptual hash).
- `ThumbnailCache` (sharded disk cache, mtime/size validation, LRU size limit) & `ThumbnailPipeline` with `QQuickAsyncImageProvider` (`fgthumb`) and FFmpeg/libheif/LibRaw/libtiff/Qt decoders.
- One UI-inspired shell (`PicturesView`, `AlbumsView` with Recent/Favourites/breadcrumbs/View all, `CollectionsView`, `MenuView`, `SettingsDialog`, Light/Dark/System themes, Ctrl+wheel tile resizing, video hover preview, search/sort/filter).

## [0.1.1] - Phase 1 Windows Packaging (2026-12-17)
### Added
- Inno Setup installer script (`installer/FolderGallery.iss`) producing `FolderGallery-Setup-<VERSION>.exe` with all DLLs bundled.
- Windows build & `windeployqt` bundling script (`scripts/build_windows_exe.ps1`) and GitHub Actions workflow (`.github/workflows/build-windows.yml`).
- Trimmed Phase 1 `vcpkg.json` dependencies (`sqlite3`, `qtbase`, `qtdeclarative`, `qtshadertools`, `catch2`) for faster Windows `.exe` builds.

## [0.1.0] - Phase 1 (2026-12-17)
### Added
- Project setup with CMake (`CMakeLists.txt`, `CMakePresets.json`), `vcpkg.json` (LGPL-safe dynamic configuration), and single-source version header generation.
- `fg_core` C++20 engine:
  - Thread-safe rotating file logger (`fg::Logger`) and Windows SEH minidump crash handler.
  - SQLite WAL database layer with RAII connection/statement/transaction wrappers and schema migrations.
  - `LibraryManager`: add single/multiple folders, duplicate and ancestor/child overlap detection with merge support, `include_subfolders` toggle, `enabled` toggle, `Remove` with persistent Undo, and `OK`/`Offline`/`Missing` drive status detection.
  - `ThreadPool`: bounded concurrency worker pool with priority scheduling (`High`, `Normal`, `Low`).
  - `Indexer`: instant-startup SQLite hydration, background reconciliation (new, modified, renamed/moved, deleted files), full scan on first add or explicit Rescan, and live directory watching (`ReadDirectoryChangesW` on Windows, polling watcher on POSIX test hosts).
- `fg_services` Qt 6 model/controller layer (`LibraryController`, `FolderListModel`, `GalleryListModel`, `AppInfo`).
- Minimal Qt Quick QML shell (`Main.qml`, empty-state "Add your first folder", Library Folders management sheet, instant-startup grid, About dialog).
- Catch2 unit tests covering database WAL/migrations, library folder overlap/merge/enable/undo/offline states, background indexer reconciliation, instant startup, thread pool priority, and logging.
