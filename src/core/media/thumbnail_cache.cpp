#include "fg/thumbnail_cache.hpp"
#include "fg/hasher.hpp"
#include "fg/logger.hpp"

#include <algorithm>
#include <fstream>
#include <vector>

namespace fg {

ThumbnailCache::ThumbnailCache(std::filesystem::path cacheDir, int64_t maxBytes)
    : cacheDir_(std::move(cacheDir)), maxBytes_(maxBytes) {
    std::error_code ec;
    if (!cacheDir_.empty()) {
        std::filesystem::create_directories(cacheDir_, ec);
    }
}

void ThumbnailCache::setCacheDir(const std::filesystem::path& dir) {
    std::lock_guard<std::mutex> lock(mutex_);
    cacheDir_ = dir;
    std::error_code ec;
    if (!cacheDir_.empty()) {
        std::filesystem::create_directories(cacheDir_, ec);
    }
}

void ThumbnailCache::setMaxBytes(int64_t maxBytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    maxBytes_ = std::max<int64_t>(1024 * 1024, maxBytes);
}

std::filesystem::path ThumbnailCache::pathForItem(const std::string& canonicalMediaPath,
                                                  int targetSizePx) const {
    const std::string key = canonicalMediaPath + "|" + std::to_string(targetSizePx);
    const std::string digest = Hasher::sha256BytesHex(
        reinterpret_cast<const uint8_t*>(key.data()), key.size());
    const std::string shard = digest.substr(0, 2);
    return cacheDir_ / shard / (digest + ".bmp");
}

bool ThumbnailCache::isCacheValid(const MediaItem& item, int targetSizePx) const {
    if (item.thumbPath.empty()) return false;
    if (item.thumbMtimeNs != item.modifiedTimeNs || item.thumbSizeBytes != item.sizeBytes) {
        return false;
    }
    const std::filesystem::path expected = pathForItem(item.path, targetSizePx);
    std::error_code ec;
    if (item.thumbPath != expected.generic_string() && !std::filesystem::exists(item.thumbPath, ec)) {
        return false;
    }
    return std::filesystem::exists(item.thumbPath, ec) &&
           std::filesystem::file_size(item.thumbPath, ec) > 54;
}

bool ThumbnailCache::writeRgbaBmp(const std::filesystem::path& outPath,
                                  const uint8_t* rgba,
                                  int width,
                                  int height) const {
    if (!rgba || width <= 0 || height <= 0) return false;
    std::error_code ec;
    std::filesystem::create_directories(outPath.parent_path(), ec);

    const std::filesystem::path tmpPath = outPath.string() + ".tmp";
    std::ofstream out(tmpPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;

    const uint32_t pixelBytes = static_cast<uint32_t>(width) * static_cast<uint32_t>(height) * 4u;
    const uint32_t fileSize = 54u + pixelBytes;

    // 14-byte BITMAPFILEHEADER + 40-byte BITMAPINFOHEADER (top-down 32-bit BGRA preserving alpha)
    uint8_t hdr[54]{};
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2] = static_cast<uint8_t>(fileSize & 0xFF);
    hdr[3] = static_cast<uint8_t>((fileSize >> 8) & 0xFF);
    hdr[4] = static_cast<uint8_t>((fileSize >> 16) & 0xFF);
    hdr[5] = static_cast<uint8_t>((fileSize >> 24) & 0xFF);
    hdr[10] = 54; // pixel data offset

    hdr[14] = 40; // DIB header size
    hdr[18] = static_cast<uint8_t>(width & 0xFF);
    hdr[19] = static_cast<uint8_t>((width >> 8) & 0xFF);
    hdr[20] = static_cast<uint8_t>((width >> 16) & 0xFF);
    hdr[21] = static_cast<uint8_t>((width >> 24) & 0xFF);

    const int32_t negH = -height; // top-down scanline order
    const uint32_t uh = static_cast<uint32_t>(negH);
    hdr[22] = static_cast<uint8_t>(uh & 0xFF);
    hdr[23] = static_cast<uint8_t>((uh >> 8) & 0xFF);
    hdr[24] = static_cast<uint8_t>((uh >> 16) & 0xFF);
    hdr[25] = static_cast<uint8_t>((uh >> 24) & 0xFF);

    hdr[26] = 1;  // planes
    hdr[28] = 32; // bpp (BGRA)

    out.write(reinterpret_cast<const char*>(hdr), sizeof(hdr));

    std::vector<uint8_t> row(static_cast<size_t>(width) * 4);
    for (int y = 0; y < height; ++y) {
        const uint8_t* src = rgba + static_cast<size_t>(y) * width * 4;
        for (int x = 0; x < width; ++x) {
            row[x * 4 + 0] = src[x * 4 + 2]; // B
            row[x * 4 + 1] = src[x * 4 + 1]; // G
            row[x * 4 + 2] = src[x * 4 + 0]; // R
            row[x * 4 + 3] = src[x * 4 + 3]; // A
        }
        out.write(reinterpret_cast<const char*>(row.data()), static_cast<std::streamsize>(row.size()));
    }
    out.flush();
    out.close();

    std::filesystem::rename(tmpPath, outPath, ec);
    if (ec) {
        std::filesystem::remove(tmpPath, ec);
        return false;
    }
    return true;
}

int64_t ThumbnailCache::currentSizeBytes() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::error_code ec;
    if (!std::filesystem::exists(cacheDir_, ec)) return 0;

    int64_t total = 0;
    for (std::filesystem::recursive_directory_iterator it(
             cacheDir_, std::filesystem::directory_options::skip_permission_denied, ec),
         end;
         it != end && !ec; it.increment(ec)) {
        if (it->is_regular_file(ec)) {
            total += static_cast<int64_t>(it->file_size(ec));
        }
    }
    return total;
}

int64_t ThumbnailCache::enforceSizeLimit() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::error_code ec;
    if (!std::filesystem::exists(cacheDir_, ec)) return 0;

    struct CachedEntry {
        std::filesystem::path path;
        int64_t size = 0;
        std::filesystem::file_time_type mtime;
    };
    std::vector<CachedEntry> files;
    int64_t total = 0;

    for (std::filesystem::recursive_directory_iterator it(
             cacheDir_, std::filesystem::directory_options::skip_permission_denied, ec),
         end;
         it != end && !ec; it.increment(ec)) {
        if (!it->is_regular_file(ec) || ec) continue;
        const auto sz = static_cast<int64_t>(it->file_size(ec));
        const auto mt = it->last_write_time(ec);
        if (!ec) {
            files.push_back(CachedEntry{it->path(), sz, mt});
            total += sz;
        }
    }

    if (total <= maxBytes_) return 0;

    std::sort(files.begin(), files.end(), [](const CachedEntry& a, const CachedEntry& b) {
        return a.mtime < b.mtime; // oldest first
    });

    int64_t freed = 0;
    for (const auto& f : files) {
        if (total <= maxBytes_) break;
        if (std::filesystem::remove(f.path, ec) && !ec) {
            total -= f.size;
            freed += f.size;
        }
    }
    FG_LOG_INFO("thumbs", "Evicted " + std::to_string(freed) + " bytes from thumbnail cache");
    return freed;
}

void ThumbnailCache::clearAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::error_code ec;
    std::filesystem::remove_all(cacheDir_, ec);
    std::filesystem::create_directories(cacheDir_, ec);
    FG_LOG_INFO("thumbs", "Cleared thumbnail cache directory");
}

} // namespace fg
