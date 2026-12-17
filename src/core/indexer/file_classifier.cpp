#include "fg/file_classifier.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_set>

namespace fg {

namespace {

const std::unordered_set<std::string_view>& imageExtensions() {
    static const std::unordered_set<std::string_view> exts = {
        "jpg", "jpeg", "jfif", "png", "apng", "gif", "bmp", "webp",
        "avif", "svg", "ico", "tif", "tiff", "heic", "heif", "psd",
        // Camera RAW formats
        "cr2", "cr3", "nef", "arw", "dng", "orf", "rw2", "raf", "pef", "srw"
    };
    return exts;
}

const std::unordered_set<std::string_view>& videoExtensions() {
    static const std::unordered_set<std::string_view> exts = {
        "mp4", "m4v", "mov", "mkv", "webm", "avi", "wmv", "flv",
        "mpg", "mpeg", "ts", "mts", "m2ts", "3gp", "3g2", "vob", "ogv"
    };
    return exts;
}

const std::unordered_set<std::string_view>& audioExtensions() {
    static const std::unordered_set<std::string_view> exts = {
        "mp3", "m4a", "aac", "wav", "flac", "ogg", "opus", "wma"
    };
    return exts;
}

} // namespace

std::string FileClassifier::toLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

MediaType FileClassifier::classifyExtension(std::string_view ext) {
    if (!ext.empty() && ext.front() == '.') {
        ext.remove_prefix(1);
    }
    const std::string lower = toLowerAscii(ext);
    if (imageExtensions().contains(lower)) return MediaType::Image;
    if (videoExtensions().contains(lower)) return MediaType::Video;
    if (audioExtensions().contains(lower)) return MediaType::Audio;
    return MediaType::Unknown;
}

bool FileClassifier::isSupportedMedia(const std::filesystem::path& path) {
    return classifyExtension(path.extension().string()) != MediaType::Unknown;
}

std::string FileClassifier::normalizePath(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::error_code ec;
    std::filesystem::path p = std::filesystem::weakly_canonical(path, ec);
    if (ec) {
        p = path.lexically_normal();
    }
    std::string s = p.generic_string();
    while (s.size() > 1 && s.back() == '/') {
#if defined(_WIN32)
        if (s.size() == 3 && s[1] == ':' && s[2] == '/') {
            break; // Keep "C:/"
        }
#endif
        s.pop_back();
    }
    return s;
}

bool FileClassifier::pathsEqual(std::string_view a, std::string_view b) {
#if defined(_WIN32)
    return toLowerAscii(a) == toLowerAscii(b);
#else
    return a == b;
#endif
}

bool FileClassifier::isSubpathOf(std::string_view child, std::string_view parent) {
    if (child.size() <= parent.size()) return false;
#if defined(_WIN32)
    const std::string c = toLowerAscii(child);
    const std::string p = toLowerAscii(parent);
#else
    const std::string c(child);
    const std::string p(parent);
#endif
    if (c.compare(0, p.size(), p) != 0) return false;
    if (p.back() == '/') return true;
    return c[p.size()] == '/';
}

} // namespace fg
