#if defined(FG_USE_CATCH_AMALGAMATED)
#include <catch_amalgamated.hpp>
#else
#include <catch2/catch_test_macros.hpp>
#endif

#include "fg/file_classifier.hpp"
#include "fg/logger.hpp"
#include "fg/thread_pool.hpp"
#include "fg/version.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <vector>

namespace {

struct TempDir {
    std::filesystem::path path;
    TempDir() {
        const auto ns = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("fg_test_util_" + std::to_string(ns));
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

} // namespace

TEST_CASE("Version matches CMake single source of truth", "[version]") {
    REQUIRE(std::string(FG_VERSION_STRING) == "0.3.2");
    REQUIRE(FG_VERSION_MAJOR == 0);
    REQUIRE(FG_VERSION_MINOR == 3);
    REQUIRE(FG_VERSION_PATCH == 2);
}

TEST_CASE("FileClassifier classifies all required image, RAW, video, and audio extensions", "[classifier]") {
    const std::vector<std::string> images = {
        "a.jpg", "a.JPEG", "a.jfif", "a.png", "a.apng", "a.gif", "a.bmp", "a.webp",
        "a.avif", "a.svg", "a.ico", "a.tif", "a.tiff", "a.heic", "a.heif", "a.psd",
        "a.cr2", "a.cr3", "a.nef", "a.arw", "a.dng", "a.orf", "a.rw2", "a.raf", "a.pef", "a.srw"
    };
    for (const auto& f : images) {
        REQUIRE(fg::FileClassifier::classifyExtension(std::filesystem::path(f).extension().string()) ==
                fg::MediaType::Image);
    }

    const std::vector<std::string> videos = {
        "v.mp4", "v.m4v", "v.mov", "v.mkv", "v.webm", "v.avi", "v.wmv", "v.flv",
        "v.mpg", "v.mpeg", "v.ts", "v.mts", "v.m2ts", "v.3gp", "v.3g2", "v.vob", "v.ogv"
    };
    for (const auto& f : videos) {
        REQUIRE(fg::FileClassifier::classifyExtension(std::filesystem::path(f).extension().string()) ==
                fg::MediaType::Video);
    }

    const std::vector<std::string> audios = {
        "m.mp3", "m.m4a", "m.aac", "m.wav", "m.flac", "m.ogg", "m.opus", "m.wma"
    };
    for (const auto& f : audios) {
        REQUIRE(fg::FileClassifier::classifyExtension(std::filesystem::path(f).extension().string()) ==
                fg::MediaType::Audio);
    }

    REQUIRE(fg::FileClassifier::classifyExtension(".txt") == fg::MediaType::Unknown);
}

TEST_CASE("ThreadPool prioritizes High tasks and isolates exceptions", "[thread_pool]") {
    fg::ThreadPool pool(1);
    std::mutex mu;
    std::vector<int> order;

    std::atomic<bool> gate{false};
    pool.enqueue(fg::TaskPriority::High, [&]() {
        while (!gate.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        throw std::runtime_error("boom"); // must not crash worker
    });

    pool.enqueue(fg::TaskPriority::Low, [&]() {
        std::lock_guard<std::mutex> l(mu);
        order.push_back(1);
    });
    pool.enqueue(fg::TaskPriority::High, [&]() {
        std::lock_guard<std::mutex> l(mu);
        order.push_back(2);
    });

    gate.store(true);
    pool.waitIdle();
    REQUIRE(order == std::vector<int>{2, 1});
}

TEST_CASE("Logger writes and rotates log files safely", "[logging]") {
    TempDir tmp;
    const auto logPath = tmp.path / "logs" / "fg.log";
    fg::Logger::instance().configure(logPath, fg::LogLevel::Info, 1024);

    for (int i = 0; i < 40; ++i) {
        FG_LOG_INFO("test", "Log entry number " + std::to_string(i) + " with padding payload abcdefghijklmnopqrstuvwxyz");
    }
    fg::Logger::instance().flush();

    REQUIRE(std::filesystem::exists(logPath));
    auto rotated = logPath;
    rotated += ".1";
    REQUIRE(std::filesystem::exists(rotated));
}
