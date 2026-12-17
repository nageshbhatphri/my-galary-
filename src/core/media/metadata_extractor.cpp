#include "fg/metadata_extractor.hpp"
#include "fg/file_classifier.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <ctime>
#include <fstream>
#include <vector>

namespace fg {

namespace {

uint16_t readU16BE(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

uint16_t readU16LE(const uint8_t* p) {
    return static_cast<uint16_t>((static_cast<uint16_t>(p[1]) << 8) | p[0]);
}

uint32_t readU32BE(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
            static_cast<uint32_t>(p[3]);
}

uint32_t readU32LE(const uint8_t* p) {
    return (static_cast<uint32_t>(p[3]) << 24) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[1]) << 8) |
            static_cast<uint32_t>(p[0]);
}

uint16_t tiffU16(const uint8_t* p, bool le) { return le ? readU16LE(p) : readU16BE(p); }
uint32_t tiffU32(const uint8_t* p, bool le) { return le ? readU32LE(p) : readU32BE(p); }

std::string readAsciiValue(const uint8_t* tiffBase, size_t tiffLen, bool le,
                           uint32_t count, uint32_t valueOrOffset, const uint8_t* inlinePtr) {
    if (count == 0) return {};
    const uint8_t* src = nullptr;
    if (count <= 4) {
        src = inlinePtr;
    } else {
        if (static_cast<size_t>(valueOrOffset) + count > tiffLen) return {};
        src = tiffBase + valueOrOffset;
    }
    std::string out(reinterpret_cast<const char*>(src), count);
    while (!out.empty() && (out.back() == '\0' || out.back() == ' ')) {
        out.pop_back();
    }
    (void)le;
    return out;
}

double readRational(const uint8_t* tiffBase, size_t tiffLen, bool le, uint32_t offset) {
    if (static_cast<size_t>(offset) + 8 > tiffLen) return 0.0;
    const uint32_t num = tiffU32(tiffBase + offset, le);
    const uint32_t den = tiffU32(tiffBase + offset + 4, le);
    if (den == 0) return 0.0;
    return static_cast<double>(num) / static_cast<double>(den);
}

std::optional<double> readGpsCoord(const uint8_t* tiffBase, size_t tiffLen, bool le,
                                   uint32_t count, uint32_t offset) {
    if (count < 3 || static_cast<size_t>(offset) + 24 > tiffLen) return std::nullopt;
    const double d = readRational(tiffBase, tiffLen, le, offset);
    const double m = readRational(tiffBase, tiffLen, le, offset + 8);
    const double s = readRational(tiffBase, tiffLen, le, offset + 16);
    return d + (m / 60.0) + (s / 3600.0);
}

void parseTiffIfd(const uint8_t* tiffBase, size_t tiffLen, bool le, uint32_t ifdOffset,
                  ExifDetails& out, int depth = 0) {
    if (depth > 4 || static_cast<size_t>(ifdOffset) + 2 > tiffLen) return;
    const uint16_t count = tiffU16(tiffBase + ifdOffset, le);
    const size_t entriesStart = static_cast<size_t>(ifdOffset) + 2;
    if (entriesStart + static_cast<size_t>(count) * 12 > tiffLen) return;

    uint32_t exifIfdOff = 0;
    uint32_t gpsIfdOff = 0;
    std::string latRef, lonRef;
    std::optional<double> latVal, lonVal;

    for (uint16_t i = 0; i < count; ++i) {
        const uint8_t* e = tiffBase + entriesStart + static_cast<size_t>(i) * 12;
        const uint16_t tag = tiffU16(e, le);
        const uint16_t type = tiffU16(e + 2, le);
        const uint32_t valCount = tiffU32(e + 4, le);
        const uint32_t valOff = tiffU32(e + 8, le);

        switch (tag) {
            case 0x0100: // ImageWidth
                if (out.width == 0) {
                    out.width = (type == 3) ? tiffU16(e + 8, le) : static_cast<int>(valOff);
                }
                break;
            case 0x0101: // ImageLength
                if (out.height == 0) {
                    out.height = (type == 3) ? tiffU16(e + 8, le) : static_cast<int>(valOff);
                }
                break;
            case 0x0112: { // Orientation
                const int orient = (type == 3) ? tiffU16(e + 8, le) : static_cast<int>(valOff);
                if (orient >= 1 && orient <= 8) out.orientation = orient;
                break;
            }
            case 0x010F: // Make
                out.cameraMake = readAsciiValue(tiffBase, tiffLen, le, valCount, valOff, e + 8);
                break;
            case 0x0110: // Model
                out.cameraModel = readAsciiValue(tiffBase, tiffLen, le, valCount, valOff, e + 8);
                break;
            case 0xA434: // LensModel
                out.lensModel = readAsciiValue(tiffBase, tiffLen, le, valCount, valOff, e + 8);
                break;
            case 0x0132: // DateTime
                if (out.dateTakenMs == 0) {
                    out.dateTakenMs = MetadataExtractor::parseExifDateTimeMs(
                        readAsciiValue(tiffBase, tiffLen, le, valCount, valOff, e + 8));
                }
                break;
            case 0x9003: // DateTimeOriginal
            case 0x9004: { // DateTimeDigitized
                const int64_t ts = MetadataExtractor::parseExifDateTimeMs(
                    readAsciiValue(tiffBase, tiffLen, le, valCount, valOff, e + 8));
                if (ts > 0 && (tag == 0x9003 || out.dateTakenMs == 0)) {
                    out.dateTakenMs = ts;
                }
                break;
            }
            case 0x829A: // ExposureTime
                out.exposureSeconds = readRational(tiffBase, tiffLen, le, valOff);
                break;
            case 0x829D: // FNumber
                out.apertureFNumber = readRational(tiffBase, tiffLen, le, valOff);
                break;
            case 0x8827: // ISOSpeedRatings
                out.iso = (type == 3) ? tiffU16(e + 8, le) : static_cast<int>(valOff);
                break;
            case 0x920A: // FocalLength
                out.focalLengthMm = readRational(tiffBase, tiffLen, le, valOff);
                break;
            case 0xA002: // PixelXDimension
                if (out.width == 0) out.width = static_cast<int>(type == 3 ? tiffU16(e + 8, le) : valOff);
                break;
            case 0xA003: // PixelYDimension
                if (out.height == 0) out.height = static_cast<int>(type == 3 ? tiffU16(e + 8, le) : valOff);
                break;
            case 0x8769: // ExifIFDPointer
                exifIfdOff = valOff;
                break;
            case 0x8825: // GPSInfoIFDPointer
                gpsIfdOff = valOff;
                break;
            // GPS tags inside GPS IFD
            case 0x0001:
                latRef = readAsciiValue(tiffBase, tiffLen, le, valCount, valOff, e + 8);
                break;
            case 0x0002:
                latVal = readGpsCoord(tiffBase, tiffLen, le, valCount, valOff);
                break;
            case 0x0003:
                lonRef = readAsciiValue(tiffBase, tiffLen, le, valCount, valOff, e + 8);
                break;
            case 0x0004:
                lonVal = readGpsCoord(tiffBase, tiffLen, le, valCount, valOff);
                break;
            default:
                break;
        }
    }

    if (latVal.has_value()) {
        double v = *latVal;
        if (!latRef.empty() && (latRef[0] == 'S' || latRef[0] == 's')) v = -v;
        out.gpsLat = v;
    }
    if (lonVal.has_value()) {
        double v = *lonVal;
        if (!lonRef.empty() && (lonRef[0] == 'W' || lonRef[0] == 'w')) v = -v;
        out.gpsLon = v;
    }

    if (exifIfdOff > 0) parseTiffIfd(tiffBase, tiffLen, le, exifIfdOff, out, depth + 1);
    if (gpsIfdOff > 0) parseTiffIfd(tiffBase, tiffLen, le, gpsIfdOff, out, depth + 1);
}

void parseTiffBlock(const uint8_t* data, size_t len, ExifDetails& out) {
    if (len < 8) return;
    bool le = false;
    if (data[0] == 'I' && data[1] == 'I') le = true;
    else if (data[0] == 'M' && data[1] == 'M') le = false;
    else return;

    const uint16_t magic = tiffU16(data + 2, le);
    if (magic != 42 && magic != 0x4F52 && magic != 0x55) return; // Standard TIFF / Olympus / Panasonic RW2
    const uint32_t ifd0 = tiffU32(data + 4, le);
    parseTiffIfd(data, len, le, ifd0, out, 0);
}

void parseJpeg(const std::vector<uint8_t>& buf, ExifDetails& out) {
    if (buf.size() < 4 || buf[0] != 0xFF || buf[1] != 0xD8) return;
    size_t pos = 2;
    while (pos + 4 <= buf.size()) {
        if (buf[pos] != 0xFF) {
            ++pos;
            continue;
        }
        const uint8_t marker = buf[pos + 1];
        if (marker == 0xD9 || marker == 0xDA) break; // EOI or SOS
        if (marker == 0x00 || (marker >= 0xD0 && marker <= 0xD7)) {
            pos += 2;
            continue;
        }
        const uint16_t segLen = readU16BE(&buf[pos + 2]);
        if (segLen < 2 || pos + 2 + segLen > buf.size()) break;

        if (marker == 0xE1 && segLen > 8 &&
            std::memcmp(&buf[pos + 4], "Exif\0\0", 6) == 0) {
            parseTiffBlock(&buf[pos + 10], segLen - 8, out);
        } else if ((marker >= 0xC0 && marker <= 0xC3) ||
                   (marker >= 0xC5 && marker <= 0xC7) ||
                   (marker >= 0xC9 && marker <= 0xCB) ||
                   (marker >= 0xCD && marker <= 0xCF)) {
            if (segLen >= 7) {
                out.height = readU16BE(&buf[pos + 5]);
                out.width = readU16BE(&buf[pos + 7]);
            }
        }
        pos += 2 + segLen;
    }
}

void parsePng(const std::vector<uint8_t>& buf, ExifDetails& out) {
    static constexpr uint8_t kSig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    if (buf.size() < 24 || std::memcmp(buf.data(), kSig, 8) != 0) return;
    if (std::memcmp(&buf[12], "IHDR", 4) == 0) {
        out.width = static_cast<int>(readU32BE(&buf[16]));
        out.height = static_cast<int>(readU32BE(&buf[20]));
    }
}

void parseGif(const std::vector<uint8_t>& buf, ExifDetails& out) {
    if (buf.size() < 10) return;
    if (std::memcmp(buf.data(), "GIF87a", 6) != 0 && std::memcmp(buf.data(), "GIF89a", 6) != 0) return;
    out.width = readU16LE(&buf[6]);
    out.height = readU16LE(&buf[8]);
}

void parseBmp(const std::vector<uint8_t>& buf, ExifDetails& out) {
    if (buf.size() < 26 || buf[0] != 'B' || buf[1] != 'M') return;
    out.width = static_cast<int>(readU32LE(&buf[18]));
    const int32_t rawH = static_cast<int32_t>(readU32LE(&buf[22]));
    out.height = rawH < 0 ? -rawH : rawH;
}

void parseWebp(const std::vector<uint8_t>& buf, ExifDetails& out) {
    if (buf.size() < 30 || std::memcmp(buf.data(), "RIFF", 4) != 0 ||
        std::memcmp(&buf[8], "WEBP", 4) != 0) {
        return;
    }
    if (std::memcmp(&buf[12], "VP8 ", 4) == 0 && buf.size() >= 30) {
        if (buf[23] == 0x9D && buf[24] == 0x01 && buf[25] == 0x2A) {
            out.width = readU16LE(&buf[26]) & 0x3FFF;
            out.height = readU16LE(&buf[28]) & 0x3FFF;
        }
    } else if (std::memcmp(&buf[12], "VP8L", 4) == 0 && buf.size() >= 25) {
        const uint32_t b = readU32LE(&buf[21]);
        out.width = static_cast<int>((b & 0x3FFF) + 1);
        out.height = static_cast<int>(((b >> 14) & 0x3FFF) + 1);
    } else if (std::memcmp(&buf[12], "VP8X", 4) == 0 && buf.size() >= 30) {
        out.width = 1 + (buf[24] | (buf[25] << 8) | (buf[26] << 16));
        out.height = 1 + (buf[27] | (buf[28] << 8) | (buf[29] << 16));
    }
}

void parsePsd(const std::vector<uint8_t>& buf, ExifDetails& out) {
    if (buf.size() < 22 || std::memcmp(buf.data(), "8BPS", 4) != 0) return;
    out.height = static_cast<int>(readU32BE(&buf[14]));
    out.width = static_cast<int>(readU32BE(&buf[18]));
}

} // namespace

int64_t MetadataExtractor::parseExifDateTimeMs(const std::string& dt) {
    // Format: "YYYY:MM:DD HH:MM:SS"
    if (dt.size() < 19) return 0;
    std::tm t{};
    try {
        t.tm_year = std::stoi(dt.substr(0, 4)) - 1900;
        t.tm_mon = std::stoi(dt.substr(5, 2)) - 1;
        t.tm_mday = std::stoi(dt.substr(8, 2));
        t.tm_hour = std::stoi(dt.substr(11, 2));
        t.tm_min = std::stoi(dt.substr(14, 2));
        t.tm_sec = std::stoi(dt.substr(17, 2));
        t.tm_isdst = -1;
    } catch (...) {
        return 0;
    }
    const std::time_t tt = std::mktime(&t);
    if (tt <= 0) return 0;
    return static_cast<int64_t>(tt) * 1000LL;
}

ExifDetails MetadataExtractor::extractImageMetadata(const std::filesystem::path& path) {
    ExifDetails details;
    std::error_code ec;
    const auto fsize = std::filesystem::file_size(path, ec);
    if (ec || fsize == 0) return details;

    // Read at most first 512 KiB of header/EXIF blocks safely
    const size_t toRead = static_cast<size_t>(std::min<uintmax_t>(fsize, 512 * 1024));
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return details;

    std::vector<uint8_t> buf(toRead);
    in.read(reinterpret_cast<char*>(buf.data()), static_cast<std::streamsize>(toRead));
    buf.resize(static_cast<size_t>(in.gcount()));
    if (buf.size() < 8) return details;

    const std::string ext = FileClassifier::toLowerAscii(path.extension().string());
    if (ext == ".jpg" || ext == ".jpeg" || ext == ".jfif") {
        parseJpeg(buf, details);
    } else if (ext == ".png" || ext == ".apng") {
        parsePng(buf, details);
    } else if (ext == ".gif") {
        parseGif(buf, details);
    } else if (ext == ".bmp") {
        parseBmp(buf, details);
    } else if (ext == ".webp") {
        parseWebp(buf, details);
    } else if (ext == ".psd") {
        parsePsd(buf, details);
    } else if (ext == ".tif" || ext == ".tiff" || ext == ".dng" || ext == ".nef" ||
               ext == ".cr2" || ext == ".arw" || ext == ".orf" || ext == ".rw2" ||
               ext == ".pef" || ext == ".srw") {
        parseTiffBlock(buf.data(), buf.size(), details);
    }

    return details;
}

} // namespace fg
