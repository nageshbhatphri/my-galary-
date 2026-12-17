#include "fg/hasher.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fg {

namespace {

uint64_t fnv1a64Update(uint64_t h, const uint8_t* data, size_t len) {
    constexpr uint64_t kPrime = 1099511628211ULL;
    for (size_t i = 0; i < len; ++i) {
        h ^= data[i];
        h *= kPrime;
    }
    return h;
}

struct Sha256Ctx {
    uint32_t state[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };
    uint64_t bitLen = 0;
    uint8_t buf[64]{};
    size_t bufLen = 0;

    static constexpr uint32_t K[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
    };

    void transform(const uint8_t block[64]) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(block[i * 4]) << 24) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
                    static_cast<uint32_t>(block[i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = std::rotr(w[i - 15], 7) ^ std::rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = std::rotr(w[i - 2], 17) ^ std::rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
        uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t temp1 = h + S1 + ch + K[i] + w[i];
            const uint32_t S0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t temp2 = S0 + maj;
            h = g; g = f; f = e; e = d + temp1;
            d = c; c = b; b = a; a = temp1 + temp2;
        }
        state[0] += a; state[1] += b; state[2] += c; state[3] += d;
        state[4] += e; state[5] += f; state[6] += g; state[7] += h;
    }

    void update(const uint8_t* data, size_t len) {
        for (size_t i = 0; i < len; ++i) {
            buf[bufLen++] = data[i];
            if (bufLen == 64) {
                transform(buf);
                bitLen += 512;
                bufLen = 0;
            }
        }
    }

    std::array<uint8_t, 32> finalize() {
        bitLen += bufLen * 8;
        buf[bufLen++] = 0x80;
        if (bufLen > 56) {
            while (bufLen < 64) buf[bufLen++] = 0;
            transform(buf);
            bufLen = 0;
        }
        while (bufLen < 56) buf[bufLen++] = 0;
        for (int i = 7; i >= 0; --i) {
            buf[bufLen++] = static_cast<uint8_t>((bitLen >> (i * 8)) & 0xFF);
        }
        transform(buf);

        std::array<uint8_t, 32> digest{};
        for (int i = 0; i < 8; ++i) {
            digest[i * 4 + 0] = static_cast<uint8_t>((state[i] >> 24) & 0xFF);
            digest[i * 4 + 1] = static_cast<uint8_t>((state[i] >> 16) & 0xFF);
            digest[i * 4 + 2] = static_cast<uint8_t>((state[i] >> 8) & 0xFF);
            digest[i * 4 + 3] = static_cast<uint8_t>(state[i] & 0xFF);
        }
        return digest;
    }
};

std::string toHex(const uint8_t* bytes, size_t len) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (size_t i = 0; i < len; ++i) {
        oss << std::setw(2) << static_cast<unsigned>(bytes[i]);
    }
    return oss.str();
}

} // namespace

std::string Hasher::fastFileHashHex(const std::filesystem::path& path) {
    std::error_code ec;
    const auto sz = std::filesystem::file_size(path, ec);
    if (ec) return {};

    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return {};

    uint64_t h = 14695981039346656037ULL;
    const uint64_t sz64 = static_cast<uint64_t>(sz);
    h = fnv1a64Update(h, reinterpret_cast<const uint8_t*>(&sz64), sizeof(sz64));

    constexpr size_t kChunk = 64 * 1024;
    std::vector<uint8_t> buf(kChunk);

    in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(kChunk));
    const size_t headRead = static_cast<size_t>(in.gcount());
    h = fnv1a64Update(h, buf.data(), headRead);

    if (sz > kChunk) {
        in.clear();
        in.seekg(static_cast<std::streamoff>(sz - std::min<uintmax_t>(sz, kChunk)));
        in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(kChunk));
        h = fnv1a64Update(h, buf.data(), static_cast<size_t>(in.gcount()));
    }

    std::ostringstream oss;
    oss << std::hex << std::setfill('0') << std::setw(16) << h;
    return oss.str();
}

std::string Hasher::sha256BytesHex(const uint8_t* data, size_t len) {
    Sha256Ctx ctx;
    if (data && len > 0) {
        ctx.update(data, len);
    }
    const auto digest = ctx.finalize();
    return toHex(digest.data(), digest.size());
}

std::string Hasher::sha256FileHex(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return {};

    Sha256Ctx ctx;
    std::array<uint8_t, 64 * 1024> buf{};
    while (in.good()) {
        in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        const auto got = static_cast<size_t>(in.gcount());
        if (got > 0) {
            ctx.update(buf.data(), got);
        }
    }
    const auto digest = ctx.finalize();
    return toHex(digest.data(), digest.size());
}

uint64_t Hasher::computePerceptualHashRgba(const uint8_t* rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return 0;

    // 1. Downsample to 32x32 luminance grid
    constexpr int N = 32;
    double gray[N][N]{};
    for (int y = 0; y < N; ++y) {
        const int srcY = std::min(height - 1, (y * height) / N);
        for (int x = 0; x < N; ++x) {
            const int srcX = std::min(width - 1, (x * width) / N);
            const uint8_t* px = rgba + (static_cast<size_t>(srcY) * width + srcX) * 4;
            gray[y][x] = 0.299 * px[0] + 0.587 * px[1] + 0.114 * px[2];
        }
    }

    // 2. 2D DCT on top-left 8x8 low-frequency coefficients
    constexpr double kPi = 3.14159265358979323846;
    double dct[8][8]{};
    double vals[63]{}; // exclude DC term [0][0]
    int idx = 0;

    for (int u = 0; u < 8; ++u) {
        for (int v = 0; v < 8; ++v) {
            double sum = 0.0;
            for (int y = 0; y < N; ++y) {
                const double cy = std::cos(((2.0 * y + 1.0) * u * kPi) / (2.0 * N));
                for (int x = 0; x < N; ++x) {
                    const double cx = std::cos(((2.0 * x + 1.0) * v * kPi) / (2.0 * N));
                    sum += gray[y][x] * cy * cx;
                }
            }
            dct[u][v] = sum;
            if (!(u == 0 && v == 0)) {
                vals[idx++] = sum;
            }
        }
    }

    std::array<double, 63> sorted{};
    std::copy(std::begin(vals), std::end(vals), sorted.begin());
    std::nth_element(sorted.begin(), sorted.begin() + 31, sorted.end());
    const double median = sorted[31];

    uint64_t hash = 0;
    int bit = 0;
    for (int u = 0; u < 8; ++u) {
        for (int v = 0; v < 8; ++v) {
            if (dct[u][v] > median) {
                hash |= (1ULL << bit);
            }
            ++bit;
        }
    }
    return hash;
}

int Hasher::hammingDistance(uint64_t a, uint64_t b) {
    return std::popcount(a ^ b);
}

} // namespace fg
