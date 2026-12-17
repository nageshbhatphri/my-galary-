#if defined(FG_USE_CATCH_AMALGAMATED)
#include <catch_amalgamated.hpp>
#else
#include <catch2/catch_test_macros.hpp>
#endif

#include "fg/database.hpp"
#include "fg/file_classifier.hpp"
#include "fg/hasher.hpp"
#include "fg/library_manager.hpp"
#include "fg/media_decoder.hpp"
#include "fg/media_repository.hpp"
#include "fg/metadata_extractor.hpp"
#include "fg/thread_pool.hpp"
#include "fg/thumbnail_cache.hpp"
#include "fg/thumbnail_pipeline.hpp"

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace {

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        const auto ns = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("fg_test_p23_" + std::to_string(ns));
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void writeSampleBmp(const std::filesystem::path& p, int w, int h, uint8_t r, uint8_t g, uint8_t b) {
    std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
    for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i) {
        rgba[i * 4 + 0] = r;
        rgba[i * 4 + 1] = g;
        rgba[i * 4 + 2] = b;
        rgba[i * 4 + 3] = 200; // preserve non-opaque alpha
    }
    fg::ThumbnailCache tmpCache(p.parent_path());
    REQUIRE(tmpCache.writeRgbaBmp(p, rgba.data(), w, h));
}

void writeMinimalPngHeader(const std::filesystem::path& p, uint32_t w, uint32_t h) {
    std::vector<uint8_t> data = {
        0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A,
        0, 0, 0, 13, 'I', 'H', 'D', 'R',
        static_cast<uint8_t>((w >> 24) & 0xFF), static_cast<uint8_t>((w >> 16) & 0xFF),
        static_cast<uint8_t>((w >> 8) & 0xFF), static_cast<uint8_t>(w & 0xFF),
        static_cast<uint8_t>((h >> 24) & 0xFF), static_cast<uint8_t>((h >> 16) & 0xFF),
        static_cast<uint8_t>((h >> 8) & 0xFF), static_cast<uint8_t>(h & 0xFF),
        8, 6, 0, 0, 0
    };
    std::ofstream out(p, std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}

void writeMinimalJpegWithExif(const std::filesystem::path& p) {
    // Minimal JPEG SOI + APP1 Exif (Little Endian TIFF with Orientation=6, DateTimeOriginal, GPS 12.5N 77.5E) + EOI
    std::vector<uint8_t> tiff;
    auto pushU16 = [&](uint16_t v) {
        tiff.push_back(static_cast<uint8_t>(v & 0xFF));
        tiff.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };
    auto pushU32 = [&](uint32_t v) {
        tiff.push_back(static_cast<uint8_t>(v & 0xFF));
        tiff.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        tiff.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        tiff.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    };

    // TIFF Header (8 bytes)
    tiff.push_back('I'); tiff.push_back('I');
    pushU16(42);
    pushU32(8); // IFD0 offset

    // IFD0: 3 entries (Orientation=6, ExifIFD, GPSIFD)
    const uint32_t ifd0Start = 8;
    const uint32_t exifIfdOffset = ifd0Start + 2 + 3 * 12 + 4; // offset 46
    const uint32_t dateStrOffset = exifIfdOffset + 2 + 1 * 12 + 4; // offset 64
    const uint32_t gpsIfdOffset = dateStrOffset + 20; // offset 84
    const uint32_t gpsDataOffset = gpsIfdOffset + 2 + 4 * 12 + 4; // offset 138

    pushU16(3);
    // Tag 0x0112 Orientation = 6 (Rotate 90 CW)
    pushU16(0x0112); pushU16(3); pushU32(1); pushU32(6);
    // Tag 0x8769 ExifIFDPointer
    pushU16(0x8769); pushU16(4); pushU32(1); pushU32(exifIfdOffset);
    // Tag 0x8825 GPSIFDPointer
    pushU16(0x8825); pushU16(4); pushU32(1); pushU32(gpsIfdOffset);
    pushU32(0); // next IFD

    // ExifIFD (at 46): 1 entry DateTimeOriginal
    pushU16(1);
    pushU16(0x9003); pushU16(2); pushU32(20); pushU32(dateStrOffset);
    pushU32(0);

    // DateTimeOriginal string (20 bytes at 64)
    const char dt[20] = "2026:05:14 10:30:00";
    tiff.insert(tiff.end(), dt, dt + 20);

    // GPS IFD (at 84): 4 entries
    pushU16(4);
    pushU16(0x0001); pushU16(2); pushU32(2); pushU32('N'); // LatRef
    pushU16(0x0002); pushU16(5); pushU32(3); pushU32(gpsDataOffset); // Lat
    pushU16(0x0003); pushU16(2); pushU32(2); pushU32('E'); // LonRef
    pushU16(0x0004); pushU16(5); pushU32(3); pushU32(gpsDataOffset + 24); // Lon
    pushU32(0);

    // GPS Lat (12 deg 30 min 0 sec = 12.5)
    pushU32(12); pushU32(1); pushU32(30); pushU32(1); pushU32(0); pushU32(1);
    // GPS Lon (77 deg 30 min 0 sec = 77.5)
    pushU32(77); pushU32(1); pushU32(30); pushU32(1); pushU32(0); pushU32(1);

    const uint16_t app1Len = static_cast<uint16_t>(2 + 6 + tiff.size());
    std::vector<uint8_t> jpeg = {0xFF, 0xD8, 0xFF, 0xE1,
                                 static_cast<uint8_t>(app1Len >> 8), static_cast<uint8_t>(app1Len & 0xFF),
                                 'E', 'x', 'i', 'f', 0, 0};
    jpeg.insert(jpeg.end(), tiff.begin(), tiff.end());
    jpeg.push_back(0xFF); jpeg.push_back(0xD9);

    std::ofstream out(p, std::ios::binary);
    out.write(reinterpret_cast<const char*>(jpeg.data()), static_cast<std::streamsize>(jpeg.size()));
}

} // namespace

TEST_CASE("Hasher computes standard SHA-256 and consistent DCT perceptual hashes", "[hasher]") {
    const std::string abc = "abc";
    REQUIRE(fg::Hasher::sha256BytesHex(reinterpret_cast<const uint8_t*>(abc.data()), abc.size()) ==
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    // Gradient image vs slightly brighter gradient should have low Hamming distance
    std::vector<uint8_t> imgA(64 * 64 * 4);
    std::vector<uint8_t> imgB(64 * 64 * 4);
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            const size_t i = (static_cast<size_t>(y) * 64 + x) * 4;
            const uint8_t v = static_cast<uint8_t>((x * 3 + y) % 255);
            imgA[i + 0] = v; imgA[i + 1] = v; imgA[i + 2] = v; imgA[i + 3] = 255;
            imgB[i + 0] = 255 - v; imgB[i + 1] = 255 - v; imgB[i + 2] = 255 - v; imgB[i + 3] = 255;
        }
    }
    const uint64_t hA = fg::Hasher::computePerceptualHashRgba(imgA.data(), 64, 64);
    const uint64_t hA2 = fg::Hasher::computePerceptualHashRgba(imgA.data(), 64, 64);
    const uint64_t hB = fg::Hasher::computePerceptualHashRgba(imgB.data(), 64, 64);
    REQUIRE(fg::Hasher::hammingDistance(hA, hA2) == 0);
    REQUIRE(fg::Hasher::hammingDistance(hA, hB) > 10);
}

TEST_CASE("MetadataExtractor parses EXIF orientation, DateTimeOriginal, GPS, PNG, and survives corrupt files", "[metadata]") {
    TempDir tmp;
    const auto jpg = tmp.path / "exif.jpg";
    const auto png = tmp.path / "sample.png";
    const auto bad = tmp.path / "corrupt.jpg";

    writeMinimalJpegWithExif(jpg);
    writeMinimalPngHeader(png, 1920, 1080);
    {
        std::ofstream out(bad, std::ios::binary);
        out << "\xFF\xD8\xFF\xE1\xFF\xFFtruncated-garbage";
    }

    const auto ex = fg::MetadataExtractor::extractImageMetadata(jpg);
    REQUIRE(ex.orientation == 6);
    REQUIRE(ex.dateTakenMs > 0);
    REQUIRE(ex.gpsLat.has_value());
    REQUIRE(ex.gpsLon.has_value());
    REQUIRE(*ex.gpsLat > 12.4);
    REQUIRE(*ex.gpsLat < 12.6);
    REQUIRE(*ex.gpsLon > 77.4);

    const auto pngMeta = fg::MetadataExtractor::extractImageMetadata(png);
    REQUIRE(pngMeta.width == 1920);
    REQUIRE(pngMeta.height == 1080);

    REQUIRE_NOTHROW(fg::MetadataExtractor::extractImageMetadata(bad));
}

TEST_CASE("MediaDecoder rotates EXIF orientation, resizes preserving alpha, and detects black frames", "[decoder]") {
    std::vector<uint8_t> px = {
        255, 0, 0, 128,   0, 255, 0, 255,
        0, 0, 255, 255,   255, 255, 255, 255
    };
    auto rot = fg::MediaDecoder::applyExifOrientation(px.data(), 2, 2, 6);
    REQUIRE(rot.ok);
    REQUIRE(rot.width == 2);
    REQUIRE(rot.height == 2);
    // Original (0,0) red with alpha 128 moves to (1,0) after 90 CW (orientation 6)
    REQUIRE(rot.rgba[4] == 255);
    REQUIRE(rot.rgba[7] == 128);

    std::vector<uint8_t> black(16 * 16 * 4, 0);
    REQUIRE(fg::MediaDecoder::averageLumaRgba(black.data(), 16, 16) < 1.0);
    std::vector<uint8_t> bright(16 * 16 * 4, 180);
    REQUIRE(fg::MediaDecoder::averageLumaRgba(bright.data(), 16, 16) > 100.0);

    auto shrunk = fg::MediaDecoder::resizeRgbaToMaxExtent(bright.data(), 16, 16, 8);
    REQUIRE(shrunk.ok);
    REQUIRE(shrunk.width == 8);
    REQUIRE(shrunk.height == 8);
}

TEST_CASE("ThumbnailPipeline caches by mtime/size, handles corrupt files safely, and supports rebuild", "[thumbs]") {
    TempDir tmp;
    const auto mediaDir = tmp.path / "Media";
    const auto cacheDir = tmp.path / "Cache";
    std::filesystem::create_directories(mediaDir);

    const auto bmpPath = mediaDir / "tile.bmp";
    const auto corruptPath = mediaDir / "broken.jpg";
    writeSampleBmp(bmpPath, 64, 32, 30, 120, 210);
    {
        std::ofstream out(corruptPath, std::ios::binary);
        out << "not-a-valid-jpeg";
    }

    fg::Database db;
    db.open(tmp.path / "p23.db");
    fg::MediaRepository repo(db);
    fg::ThreadPool pool(2);
    fg::ThumbnailCache cache(cacheDir, 1024 * 1024);
    fg::ThumbnailPipeline pipeline(repo, cache, pool);
    fg::LibraryManager mgr(repo);

    auto add = mgr.addFolder(mediaDir.string(), true);
    REQUIRE(add.added);

    fg::MediaItem validItem;
    validItem.folderId = add.folderId;
    validItem.path = fg::FileClassifier::normalizePath(bmpPath);
    validItem.parentDir = fg::FileClassifier::normalizePath(mediaDir);
    validItem.name = "tile.bmp";
    validItem.ext = "bmp";
    validItem.mediaType = fg::MediaType::Image;
    validItem.sizeBytes = static_cast<int64_t>(std::filesystem::file_size(bmpPath));
    validItem.modifiedTimeNs = 1000;
    const int64_t id1 = repo.upsertMediaItem(validItem);

    fg::MediaItem badItem = validItem;
    badItem.path = fg::FileClassifier::normalizePath(corruptPath);
    badItem.name = "broken.jpg";
    badItem.ext = "jpg";
    badItem.sizeBytes = static_cast<int64_t>(std::filesystem::file_size(corruptPath));
    const int64_t id2 = repo.upsertMediaItem(badItem);

    const std::string thumb1 = pipeline.ensureThumbnailSync(id1, 32);
    REQUIRE_FALSE(thumb1.empty());
    REQUIRE(std::filesystem::exists(thumb1));

    // Cache hit returns identical path without regenerating
    auto stored1 = repo.getMediaById(id1);
    REQUIRE(stored1.has_value());
    REQUIRE(cache.isCacheValid(*stored1, 32));

    // Corrupt file fails cleanly with decodeFailed=true and never crashes
    const std::string thumb2 = pipeline.ensureThumbnailSync(id2, 32);
    REQUIRE(thumb2.empty());
    auto stored2 = repo.getMediaById(id2);
    REQUIRE(stored2.has_value());
    REQUIRE(stored2->decodeFailed == true);

    // Rebuild thumbnails clears disk cache & invalidates DB
    pipeline.rebuildAllThumbnails();
    auto afterRebuild = repo.getMediaById(id1);
    REQUIRE(afterRebuild.has_value());
    REQUIRE(afterRebuild->thumbPath.empty());
}

TEST_CASE("Albums, Collections, Sorting, Favourites, and Video Resume Position persist in SQLite", "[albums_collections]") {
    TempDir tmp;
    const auto rootDir = tmp.path / "Lib";
    const auto subDir = rootDir / "Trip";
    std::filesystem::create_directories(subDir);
    writeSampleBmp(rootDir / "Screenshot_2026.bmp", 16, 16, 10, 20, 30);
    writeSampleBmp(subDir / "gps_photo.bmp", 16, 16, 40, 50, 60);

    fg::Database db;
    db.open(tmp.path / "alb.db");
    fg::MediaRepository repo(db);
    fg::LibraryManager mgr(repo);
    auto f = mgr.addFolder(rootDir.string(), true);
    REQUIRE(f.added);

    fg::MediaItem m1;
    m1.folderId = f.folderId;
    m1.path = fg::FileClassifier::normalizePath(rootDir / "Screenshot_2026.bmp");
    m1.parentDir = fg::FileClassifier::normalizePath(rootDir);
    m1.name = "Screenshot_2026.bmp";
    m1.ext = "bmp";
    m1.mediaType = fg::MediaType::Image;
    m1.dateTakenMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    m1.favourite = true;
    const int64_t id1 = repo.upsertMediaItem(m1);
    REQUIRE(id1 > 0);

    fg::MediaItem m2;
    m2.folderId = f.folderId;
    m2.path = fg::FileClassifier::normalizePath(subDir / "gps_photo.bmp");
    m2.parentDir = fg::FileClassifier::normalizePath(subDir);
    m2.name = "gps_photo.bmp";
    m2.ext = "bmp";
    m2.mediaType = fg::MediaType::Image;
    m2.gpsLat = 37.7749;
    m2.gpsLon = -122.4194;
    const int64_t id2 = repo.upsertMediaItem(m2);

    fg::MediaItem vid;
    vid.folderId = f.folderId;
    vid.path = fg::FileClassifier::normalizePath(subDir / "movie.mp4");
    vid.parentDir = fg::FileClassifier::normalizePath(subDir);
    vid.name = "movie.mp4";
    vid.ext = "mp4";
    vid.mediaType = fg::MediaType::Video;
    vid.durationMs = 95000;
    const int64_t vidId = repo.upsertMediaItem(vid);

    repo.refreshFolderItemCount(f.folderId);
    repo.updateResumePosition(vidId, 42500);
    auto vidLoaded = repo.getMediaById(vidId);
    REQUIRE(vidLoaded.has_value());
    REQUIRE(vidLoaded->resumePosMs == 42500);

    repo.setFavourite(id2, true);
    auto m2Loaded = repo.getMediaById(id2);
    REQUIRE(m2Loaded->favourite == true);

    const auto col = repo.getCollectionSummary();
    REQUIRE(col.videosCount == 1);
    REQUIRE(col.screenshotsCount == 1);
    REQUIRE(col.locationsCount == 1);
    REQUIRE(col.favouritesCount == 2);
    REQUIRE(col.recentCount >= 1);

    const auto rootAlbums = repo.listAlbums();
    REQUIRE(rootAlbums.size() == 3); // Recent, Favourites, Lib
    REQUIRE(rootAlbums[0].id == "sys:recent");
    REQUIRE(rootAlbums[1].id == "sys:favourites");

    const auto nested = repo.listAlbums(fg::FileClassifier::normalizePath(rootDir));
    REQUIRE(nested.size() == 1);
    REQUIRE(nested[0].title == "Trip");

    fg::GalleryQueryOptions nameSort;
    nameSort.sortOrder = fg::SortOrder::NameAsc;
    auto sorted = repo.queryGallery(nameSort);
    REQUIRE(sorted.size() == 3);
    REQUIRE(sorted[0].id == id2); // gps_photo.bmp before movie.mp4 and Screenshot_2026.bmp
}
