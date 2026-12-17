#include "fg/media_decoder.hpp"
#include "fg/file_classifier.hpp"
#include "fg/logger.hpp"
#include "fg/metadata_extractor.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <memory>

#if defined(FG_HAS_FFMPEG)
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}
#endif

#if defined(FG_HAS_LIBHEIF)
#include <libheif/heif.h>
#endif

#if defined(FG_HAS_LIBRAW)
#include <libraw/libraw.h>
#endif

#if defined(FG_HAS_LIBTIFF)
#include <tiffio.h>
#endif

namespace fg {

namespace {

bool isValidDim(int w, int h) {
    return w > 0 && h > 0 &&
           w <= MediaDecoder::kMaxSafeDimension &&
           h <= MediaDecoder::kMaxSafeDimension &&
           static_cast<int64_t>(w) * static_cast<int64_t>(h) <= 128LL * 1024LL * 1024LL;
}

#if defined(FG_HAS_FFMPEG)
struct AVFormatDeleter {
    void operator()(AVFormatContext* p) const {
        if (p) avformat_close_input(&p);
    }
};
struct AVCodecDeleter {
    void operator()(AVCodecContext* p) const {
        if (p) avcodec_free_context(&p);
    }
};
struct AVFrameDeleter {
    void operator()(AVFrame* p) const {
        if (p) av_frame_free(&p);
    }
};
struct AVPacketDeleter {
    void operator()(AVPacket* p) const {
        if (p) av_packet_free(&p);
    }
};
struct SwsDeleter {
    void operator()(SwsContext* p) const {
        if (p) sws_freeContext(p);
    }
};

DecodedRgba decodeVideoFrameWithFfmpeg(const std::filesystem::path& path,
                                       int64_t seekMs,
                                       int maxExtentPx,
                                       bool skipBlackFrames) {
    DecodedRgba out;
    AVFormatContext* rawFmt = nullptr;
    const std::string pathStr = path.string();
    if (avformat_open_input(&rawFmt, pathStr.c_str(), nullptr, nullptr) < 0 || !rawFmt) {
        out.error = "avformat_open_input failed";
        return out;
    }
    std::unique_ptr<AVFormatContext, AVFormatDeleter> fmt(rawFmt);
    if (avformat_find_stream_info(fmt.get(), nullptr) < 0) {
        out.error = "avformat_find_stream_info failed";
        return out;
    }

    const AVCodec* codec = nullptr;
    const int streamIdx = av_find_best_stream(fmt.get(), AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
    if (streamIdx < 0 || !codec) {
        out.error = "No video stream found";
        return out;
    }

    AVStream* st = fmt->streams[streamIdx];
    std::unique_ptr<AVCodecContext, AVCodecDeleter> ctx(avcodec_alloc_context3(codec));
    if (!ctx) return out;
    if (avcodec_parameters_to_context(ctx.get(), st->codecpar) < 0) return out;
    if (avcodec_open2(ctx.get(), codec, nullptr) < 0) return out;

    if (fmt->duration > 0) {
        out.durationMs = fmt->duration / (AV_TIME_BASE / 1000);
    }
    out.sourceWidth = ctx->width;
    out.sourceHeight = ctx->height;
    if (!isValidDim(ctx->width, ctx->height)) {
        out.error = "Invalid video dimensions";
        return out;
    }

    // Read stream rotation side data if present
    int rotationDeg = 0;
    const AVPacketSideData* sd = av_packet_side_data_get(
        st->codecpar->coded_side_data, st->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    if (sd && sd->size >= 9 * sizeof(int32_t)) {
        const double theta = -av_display_rotation_get(reinterpret_cast<const int32_t*>(sd->data));
        const int deg = static_cast<int>(std::llround(theta)) % 360;
        rotationDeg = (deg + 360) % 360;
    }
    out.orientation = (rotationDeg == 90) ? 6 : (rotationDeg == 180) ? 3 : (rotationDeg == 270) ? 8 : 1;

    std::vector<int64_t> candidatesMs;
    if (seekMs >= 0) {
        candidatesMs.push_back(seekMs);
    } else if (out.durationMs > 2000) {
        candidatesMs = {out.durationMs / 10, out.durationMs / 4, out.durationMs / 2, 1000, 0};
    } else {
        candidatesMs = {0};
    }

    std::unique_ptr<AVPacket, AVPacketDeleter> pkt(av_packet_alloc());
    std::unique_ptr<AVFrame, AVFrameDeleter> frame(av_frame_alloc());

    auto decodeOneFrameAt = [&](int64_t targetMs) -> DecodedRgba {
        DecodedRgba candidate;
        if (targetMs > 0) {
            const int64_t ts = av_rescale_q(targetMs, AVRational{1, 1000}, st->time_base);
            av_seek_frame(fmt.get(), streamIdx, ts, AVSEEK_FLAG_BACKWARD);
            avcodec_flush_buffers(ctx.get());
        }

        int attempts = 0;
        while (av_read_frame(fmt.get(), pkt.get()) >= 0 && attempts < 120) {
            if (pkt->stream_index == streamIdx) {
                ++attempts;
                if (avcodec_send_packet(ctx.get(), pkt.get()) >= 0) {
                    if (avcodec_receive_frame(ctx.get(), frame.get()) == 0) {
                        int dstW = frame->width;
                        int dstH = frame->height;
                        if (maxExtentPx > 0 && (dstW > maxExtentPx || dstH > maxExtentPx)) {
                            const double scale = static_cast<double>(maxExtentPx) / std::max(dstW, dstH);
                            dstW = std::max(1, static_cast<int>(std::lround(dstW * scale)));
                            dstH = std::max(1, static_cast<int>(std::lround(dstH * scale)));
                        }
                        std::unique_ptr<SwsContext, SwsDeleter> sws(sws_getContext(
                            frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
                            dstW, dstH, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr));
                        if (sws) {
                            candidate.rgba.resize(static_cast<size_t>(dstW) * dstH * 4);
                            uint8_t* dstData[4] = {candidate.rgba.data(), nullptr, nullptr, nullptr};
                            int dstLinesize[4] = {dstW * 4, 0, 0, 0};
                            sws_scale(sws.get(), frame->data, frame->linesize, 0, frame->height, dstData, dstLinesize);
                            candidate.width = dstW;
                            candidate.height = dstH;
                            candidate.ok = true;
                        }
                        av_packet_unref(pkt.get());
                        break;
                    }
                }
            }
            av_packet_unref(pkt.get());
        }
        return candidate;
    };

    DecodedRgba best;
    for (int64_t ms : candidatesMs) {
        DecodedRgba cand = decodeOneFrameAt(ms);
        if (!cand.ok) continue;
        best = std::move(cand);
        if (!skipBlackFrames || MediaDecoder::averageLumaRgba(best.rgba.data(), best.width, best.height) >= 16.0) {
            break;
        }
    }

    if (best.ok) {
        auto oriented = MediaDecoder::applyExifOrientation(
            best.rgba.data(), best.width, best.height, out.orientation);
        out.ok = oriented.ok;
        out.width = oriented.width;
        out.height = oriented.height;
        out.rgba = std::move(oriented.rgba);
    }
    return out;
}
#endif

#if defined(FG_HAS_LIBHEIF)
DecodedRgba decodeWithLibHeif(const std::filesystem::path& path, int maxExtentPx) {
    DecodedRgba out;
    struct CtxDeleter { void operator()(heif_context* c) const { if (c) heif_context_free(c); } };
    struct HandleDeleter { void operator()(heif_image_handle* h) const { if (h) heif_image_handle_release(h); } };
    struct ImgDeleter { void operator()(heif_image* i) const { if (i) heif_image_release(i); } };

    std::unique_ptr<heif_context, CtxDeleter> ctx(heif_context_alloc());
    if (!ctx) return out;
    const std::string p = path.string();
    if (heif_context_read_from_file(ctx.get(), p.c_str(), nullptr).code != heif_error_Ok) {
        return out;
    }

    heif_image_handle* rawHandle = nullptr;
    if (heif_context_get_primary_image_handle(ctx.get(), &rawHandle).code != heif_error_Ok || !rawHandle) {
        return out;
    }
    std::unique_ptr<heif_image_handle, HandleDeleter> handle(rawHandle);
    out.sourceWidth = heif_image_handle_get_width(handle.get());
    out.sourceHeight = heif_image_handle_get_height(handle.get());
    if (!isValidDim(out.sourceWidth, out.sourceHeight)) return out;

    heif_image* rawImg = nullptr;
    if (heif_decode_image(handle.get(), &rawImg, heif_colorspace_RGB, heif_chroma_interleaved_RGBA, nullptr).code != heif_error_Ok || !rawImg) {
        return out;
    }
    std::unique_ptr<heif_image, ImgDeleter> img(rawImg);

    int stride = 0;
    const uint8_t* data = heif_image_get_plane_readonly(img.get(), heif_channel_interleaved, &stride);
    const int w = heif_image_get_width(img.get(), heif_channel_interleaved);
    const int h = heif_image_get_height(img.get(), heif_channel_interleaved);
    if (!data || !isValidDim(w, h)) return out;

    std::vector<uint8_t> tight(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        std::memcpy(tight.data() + static_cast<size_t>(y) * w * 4, data + static_cast<size_t>(y) * stride, static_cast<size_t>(w) * 4);
    }
    if (maxExtentPx > 0) {
        auto resized = MediaDecoder::resizeRgbaToMaxExtent(tight.data(), w, h, maxExtentPx);
        resized.sourceWidth = out.sourceWidth;
        resized.sourceHeight = out.sourceHeight;
        return resized;
    }
    out.ok = true;
    out.width = w;
    out.height = h;
    out.rgba = std::move(tight);
    return out;
}
#endif

#if defined(FG_HAS_LIBRAW)
DecodedRgba decodeWithLibRaw(const std::filesystem::path& path, int maxExtentPx) {
    DecodedRgba out;
    auto raw = std::make_unique<LibRaw>();
    const std::string p = path.string();
    if (raw->open_file(p.c_str()) != LIBRAW_SUCCESS) return out;

    out.sourceWidth = raw->imgdata.sizes.width;
    out.sourceHeight = raw->imgdata.sizes.height;
    raw->imgdata.params.half_size = 1; // Fast preview for gallery thumbnails
    raw->imgdata.params.use_camera_wb = 1;
    if (raw->unpack() != LIBRAW_SUCCESS || raw->dcraw_process() != LIBRAW_SUCCESS) {
        return out;
    }

    int err = 0;
    std::unique_ptr<libraw_processed_image_t, decltype(&LibRaw::dcraw_clear_mem)> img(
        raw->dcraw_make_mem_image(&err), &LibRaw::dcraw_clear_mem);
    if (!img || img->type != LIBRAW_IMAGE_BITMAP || !isValidDim(img->width, img->height)) {
        return out;
    }

    std::vector<uint8_t> rgba(static_cast<size_t>(img->width) * img->height * 4, 255);
    const size_t pxCount = static_cast<size_t>(img->width) * img->height;
    if (img->colors == 3 && img->bits == 8) {
        for (size_t i = 0; i < pxCount; ++i) {
            rgba[i * 4 + 0] = img->data[i * 3 + 0];
            rgba[i * 4 + 1] = img->data[i * 3 + 1];
            rgba[i * 4 + 2] = img->data[i * 3 + 2];
        }
    } else {
        return out;
    }

    if (maxExtentPx > 0) {
        auto resized = MediaDecoder::resizeRgbaToMaxExtent(rgba.data(), img->width, img->height, maxExtentPx);
        resized.sourceWidth = out.sourceWidth;
        resized.sourceHeight = out.sourceHeight;
        return resized;
    }
    out.ok = true;
    out.width = img->width;
    out.height = img->height;
    out.rgba = std::move(rgba);
    return out;
}
#endif

#if defined(FG_HAS_LIBTIFF)
DecodedRgba decodeWithLibTiff(const std::filesystem::path& path, int maxExtentPx) {
    DecodedRgba out;
    struct TiffDeleter { void operator()(TIFF* t) const { if (t) TIFFClose(t); } };
    std::unique_ptr<TIFF, TiffDeleter> tif(TIFFOpen(path.string().c_str(), "r"));
    if (!tif) return out;

    uint32_t w = 0, h = 0;
    TIFFGetField(tif.get(), TIFFTAG_IMAGEWIDTH, &w);
    TIFFGetField(tif.get(), TIFFTAG_IMAGELENGTH, &h);
    if (!isValidDim(static_cast<int>(w), static_cast<int>(h))) return out;

    out.sourceWidth = static_cast<int>(w);
    out.sourceHeight = static_cast<int>(h);
    std::vector<uint32_t> raster(static_cast<size_t>(w) * h);
    if (!TIFFReadRGBAImageOriented(tif.get(), w, h, raster.data(), ORIENTATION_TOPLEFT, 0)) {
        return out;
    }
    std::vector<uint8_t> rgba(static_cast<size_t>(w) * h * 4);
    for (size_t i = 0; i < raster.size(); ++i) {
        const uint32_t px = raster[i];
        rgba[i * 4 + 0] = static_cast<uint8_t>(TIFFGetR(px));
        rgba[i * 4 + 1] = static_cast<uint8_t>(TIFFGetG(px));
        rgba[i * 4 + 2] = static_cast<uint8_t>(TIFFGetB(px));
        rgba[i * 4 + 3] = static_cast<uint8_t>(TIFFGetA(px));
    }
    if (maxExtentPx > 0) {
        auto resized = MediaDecoder::resizeRgbaToMaxExtent(rgba.data(), static_cast<int>(w), static_cast<int>(h), maxExtentPx);
        resized.sourceWidth = out.sourceWidth;
        resized.sourceHeight = out.sourceHeight;
        return resized;
    }
    out.ok = true;
    out.width = static_cast<int>(w);
    out.height = static_cast<int>(h);
    out.rgba = std::move(rgba);
    return out;
}
#endif

// Built-in pure C++20 24/32-bit uncompressed BMP decoder (supports unit testing & Windows BMPs)
DecodedRgba decodeBmpBuiltIn(const std::filesystem::path& path) {
    DecodedRgba out;
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) return out;

    uint8_t hdr[54]{};
    in.read(reinterpret_cast<char*>(hdr), 54);
    if (in.gcount() != 54 || hdr[0] != 'B' || hdr[1] != 'M') return out;

    const uint32_t offset = hdr[10] | (hdr[11] << 8) | (hdr[12] << 16) | (hdr[13] << 24);
    const int32_t w = static_cast<int32_t>(hdr[18] | (hdr[19] << 8) | (hdr[20] << 16) | (hdr[21] << 24));
    const int32_t rawH = static_cast<int32_t>(hdr[22] | (hdr[23] << 8) | (hdr[24] << 16) | (hdr[25] << 24));
    const uint16_t bpp = static_cast<uint16_t>(hdr[28] | (hdr[29] << 8));
    const uint32_t comp = hdr[30] | (hdr[31] << 8) | (hdr[32] << 16) | (hdr[33] << 24);
    const bool topDown = rawH < 0;
    const int h = topDown ? -rawH : rawH;
    if (comp != 0 || (bpp != 24 && bpp != 32) || !isValidDim(w, h)) return out;

    in.seekg(offset);
    const size_t rowStride = ((static_cast<size_t>(w) * bpp + 31) / 32) * 4;
    std::vector<uint8_t> rowBuf(rowStride);
    out.rgba.resize(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        in.read(reinterpret_cast<char*>(rowBuf.data()), static_cast<std::streamsize>(rowStride));
        if (static_cast<size_t>(in.gcount()) != rowStride) return {};
        const int dstY = topDown ? y : (h - 1 - y);
        uint8_t* dst = out.rgba.data() + static_cast<size_t>(dstY) * w * 4;
        for (int x = 0; x < w; ++x) {
            if (bpp == 24) {
                dst[x * 4 + 0] = rowBuf[x * 3 + 2];
                dst[x * 4 + 1] = rowBuf[x * 3 + 1];
                dst[x * 4 + 2] = rowBuf[x * 3 + 0];
                dst[x * 4 + 3] = 255;
            } else {
                dst[x * 4 + 0] = rowBuf[x * 4 + 2];
                dst[x * 4 + 1] = rowBuf[x * 4 + 1];
                dst[x * 4 + 2] = rowBuf[x * 4 + 0];
                dst[x * 4 + 3] = rowBuf[x * 4 + 3];
            }
        }
    }
    out.ok = true;
    out.width = w;
    out.height = h;
    out.sourceWidth = w;
    out.sourceHeight = h;
    return out;
}

} // namespace

DecodedRgba MediaDecoder::applyExifOrientation(const uint8_t* rgba, int width, int height, int orientation) {
    DecodedRgba out;
    if (!rgba || !isValidDim(width, height)) return out;

    const bool swapAxes = (orientation >= 5 && orientation <= 8);
    const int dstW = swapAxes ? height : width;
    const int dstH = swapAxes ? width : height;
    out.width = dstW;
    out.height = dstH;
    out.sourceWidth = dstW;
    out.sourceHeight = dstH;
    out.orientation = 1;
    out.rgba.resize(static_cast<size_t>(dstW) * dstH * 4);

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            int dx = x, dy = y;
            switch (orientation) {
                case 2: dx = width - 1 - x; dy = y; break;
                case 3: dx = width - 1 - x; dy = height - 1 - y; break;
                case 4: dx = x; dy = height - 1 - y; break;
                case 5: dx = y; dy = x; break;
                case 6: dx = height - 1 - y; dy = x; break;
                case 7: dx = height - 1 - y; dy = width - 1 - x; break;
                case 8: dx = y; dy = width - 1 - x; break;
                default: break;
            }
            const size_t srcIdx = (static_cast<size_t>(y) * width + x) * 4;
            const size_t dstIdx = (static_cast<size_t>(dy) * dstW + dx) * 4;
            std::memcpy(&out.rgba[dstIdx], &rgba[srcIdx], 4);
        }
    }
    out.ok = true;
    return out;
}

DecodedRgba MediaDecoder::resizeRgbaToMaxExtent(const uint8_t* rgba, int width, int height, int maxExtentPx) {
    DecodedRgba out;
    if (!rgba || !isValidDim(width, height) || maxExtentPx <= 0) return out;

    if (width <= maxExtentPx && height <= maxExtentPx) {
        out.ok = true;
        out.width = width;
        out.height = height;
        out.sourceWidth = width;
        out.sourceHeight = height;
        out.rgba.assign(rgba, rgba + static_cast<size_t>(width) * height * 4);
        return out;
    }

    const double scale = static_cast<double>(maxExtentPx) / std::max(width, height);
    const int dstW = std::max(1, static_cast<int>(std::lround(width * scale)));
    const int dstH = std::max(1, static_cast<int>(std::lround(height * scale)));

    out.width = dstW;
    out.height = dstH;
    out.sourceWidth = width;
    out.sourceHeight = height;
    out.rgba.resize(static_cast<size_t>(dstW) * dstH * 4);

    const double xRatio = static_cast<double>(width) / dstW;
    const double yRatio = static_cast<double>(height) / dstH;

    for (int y = 0; y < dstH; ++y) {
        const double sy = std::min<double>(height - 1, y * yRatio);
        const int y0 = static_cast<int>(sy);
        const int y1 = std::min(height - 1, y0 + 1);
        const double fy = sy - y0;

        for (int x = 0; x < dstW; ++x) {
            const double sx = std::min<double>(width - 1, x * xRatio);
            const int x0 = static_cast<int>(sx);
            const int x1 = std::min(width - 1, x0 + 1);
            const double fx = sx - x0;

            const uint8_t* p00 = rgba + (static_cast<size_t>(y0) * width + x0) * 4;
            const uint8_t* p10 = rgba + (static_cast<size_t>(y0) * width + x1) * 4;
            const uint8_t* p01 = rgba + (static_cast<size_t>(y1) * width + x0) * 4;
            const uint8_t* p11 = rgba + (static_cast<size_t>(y1) * width + x1) * 4;

            uint8_t* dst = out.rgba.data() + (static_cast<size_t>(y) * dstW + x) * 4;
            for (int c = 0; c < 4; ++c) {
                const double top = p00[c] * (1.0 - fx) + p10[c] * fx;
                const double bot = p01[c] * (1.0 - fx) + p11[c] * fx;
                dst[c] = static_cast<uint8_t>(std::clamp(std::lround(top * (1.0 - fy) + bot * fy), 0L, 255L));
            }
        }
    }
    out.ok = true;
    return out;
}

double MediaDecoder::averageLumaRgba(const uint8_t* rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return 0.0;
    const size_t total = static_cast<size_t>(width) * height;
    const size_t step = std::max<size_t>(1, total / 4096);
    double sum = 0.0;
    size_t samples = 0;
    for (size_t i = 0; i < total; i += step) {
        const uint8_t* px = rgba + i * 4;
        sum += 0.299 * px[0] + 0.587 * px[1] + 0.114 * px[2];
        ++samples;
    }
    return samples > 0 ? (sum / static_cast<double>(samples)) : 0.0;
}

DecodedRgba MediaDecoder::decodeThumbnail(const std::filesystem::path& path,
                                          MediaType type,
                                          int maxExtentPx) {
    DecodedRgba out;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        out.error = "File missing or unreadable";
        return out;
    }

    if (type == MediaType::Video) {
#if defined(FG_HAS_FFMPEG)
        return decodeVideoFrameWithFfmpeg(path, -1, maxExtentPx, true);
#else
        out.error = "FFmpeg decoder not enabled in this build";
        return out;
#endif
    }

    if (type == MediaType::Image) {
        const std::string ext = FileClassifier::toLowerAscii(path.extension().string());
        if (ext == ".bmp") {
            auto bmp = decodeBmpBuiltIn(path);
            if (bmp.ok) {
                return resizeRgbaToMaxExtent(bmp.rgba.data(), bmp.width, bmp.height, maxExtentPx);
            }
        }
#if defined(FG_HAS_LIBHEIF)
        if (ext == ".heic" || ext == ".heif" || ext == ".avif") {
            auto heif = decodeWithLibHeif(path, maxExtentPx);
            if (heif.ok) return heif;
        }
#endif
#if defined(FG_HAS_LIBRAW)
        if (ext == ".cr2" || ext == ".cr3" || ext == ".nef" || ext == ".arw" || ext == ".dng" ||
            ext == ".orf" || ext == ".rw2" || ext == ".raf" || ext == ".pef" || ext == ".srw") {
            auto raw = decodeWithLibRaw(path, maxExtentPx);
            if (raw.ok) {
                const auto exif = MetadataExtractor::extractImageMetadata(path);
                return applyExifOrientation(raw.rgba.data(), raw.width, raw.height, exif.orientation);
            }
        }
#endif
#if defined(FG_HAS_LIBTIFF)
        if (ext == ".tif" || ext == ".tiff") {
            auto tif = decodeWithLibTiff(path, maxExtentPx);
            if (tif.ok) return tif;
        }
#endif
#if defined(FG_HAS_FFMPEG)
        // FFmpeg image demuxer fallback (APNG, WebP, JPEG, PNG, GIF, PSD, etc.)
        auto ff = decodeVideoFrameWithFfmpeg(path, 0, maxExtentPx, false);
        if (ff.ok) return ff;
#endif
    }

    out.error = "Unsupported or corrupt media";
    return out;
}

DecodedRgba MediaDecoder::extractVideoFrameAt(const std::filesystem::path& path,
                                              int64_t positionMs,
                                              int maxExtentPx) {
#if defined(FG_HAS_FFMPEG)
    return decodeVideoFrameWithFfmpeg(path, positionMs, maxExtentPx, false);
#else
    (void)path;
    (void)positionMs;
    (void)maxExtentPx;
    DecodedRgba out;
    out.error = "FFmpeg decoder not enabled";
    return out;
#endif
}

} // namespace fg
