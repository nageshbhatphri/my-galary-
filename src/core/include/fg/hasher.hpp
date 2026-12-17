#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fg {

class Hasher {
public:
    // Fast 64-bit hex fingerprint (head+tail+size or full small file) for quick matching
    static std::string fastFileHashHex(const std::filesystem::path& path);

    // Cryptographic SHA-256 hex digest for exact duplicate matching & verification
    static std::string sha256FileHex(const std::filesystem::path& path);
    static std::string sha256BytesHex(const uint8_t* data, size_t len);

    // 64-bit DCT perceptual hash (pHash) from RGBA/RGB or grayscale pixel buffer
    static uint64_t computePerceptualHashRgba(const uint8_t* rgba, int width, int height);
    static int hammingDistance(uint64_t a, uint64_t b);
};

} // namespace fg
