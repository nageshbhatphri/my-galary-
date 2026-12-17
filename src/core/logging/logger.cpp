#include "fg/logger.hpp"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace fg {

namespace {

const char* levelName(LogLevel level) {
    switch (level) {
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info:  return "INFO ";
        case LogLevel::Warn:  return "WARN ";
        case LogLevel::Error: return "ERROR";
    }
    return "INFO ";
}

std::string formatTimestamp() {
    using namespace std::chrono;
    const auto now = system_clock::now();
    const auto tt = system_clock::to_time_t(now);
    const auto ms = duration_cast<milliseconds>(now.time_since_epoch()) % 1000;

    std::tm tmBuf{};
#if defined(_WIN32)
    localtime_s(&tmBuf, &tt);
#else
    localtime_r(&tt, &tmBuf);
#endif

    std::ostringstream oss;
    oss << std::put_time(&tmBuf, "%Y-%m-%d %H:%M:%S")
        << '.' << std::setw(3) << std::setfill('0') << ms.count();
    return oss.str();
}

} // namespace

Logger& Logger::instance() {
    static Logger inst;
    return inst;
}

Logger::~Logger() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stream_.is_open()) {
        stream_.flush();
        stream_.close();
    }
}

void Logger::configure(const std::filesystem::path& logFilePath,
                       LogLevel minLevel,
                       size_t maxBytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stream_.is_open()) {
        stream_.flush();
        stream_.close();
    }

    path_ = logFilePath;
    minLevel_ = minLevel;
    maxBytes_ = maxBytes > 1024 ? maxBytes : 1024;
    currentBytes_ = 0;

    std::error_code ec;
    if (!path_.parent_path().empty()) {
        std::filesystem::create_directories(path_.parent_path(), ec);
    }

    if (std::filesystem::exists(path_, ec)) {
        currentBytes_ = static_cast<size_t>(std::filesystem::file_size(path_, ec));
    }

    stream_.open(path_, std::ios::app | std::ios::out);
    rotateIfNeededLocked();
}

void Logger::setMinLevel(LogLevel level) {
    std::lock_guard<std::mutex> lock(mutex_);
    minLevel_ = level;
}

LogLevel Logger::minLevel() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return minLevel_;
}

std::filesystem::path Logger::logFilePath() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return path_;
}

void Logger::rotateIfNeededLocked() {
    if (path_.empty() || currentBytes_ < maxBytes_) {
        return;
    }

    if (stream_.is_open()) {
        stream_.flush();
        stream_.close();
    }

    std::error_code ec;
    auto backup = path_;
    backup += ".1";
    std::filesystem::remove(backup, ec);
    std::filesystem::rename(path_, backup, ec);

    currentBytes_ = 0;
    stream_.open(path_, std::ios::trunc | std::ios::out);
}

void Logger::log(LogLevel level, std::string_view component, std::string_view message) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (static_cast<int>(level) < static_cast<int>(minLevel_)) {
        return;
    }
    if (!stream_.is_open()) {
        return;
    }

    const std::string line = formatTimestamp() + " [" + levelName(level) + "] [" +
                             std::string(component) + "] " + std::string(message) + "\n";
    stream_ << line;
    stream_.flush();
    currentBytes_ += line.size();
    rotateIfNeededLocked();
}

void Logger::flush() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stream_.is_open()) {
        stream_.flush();
    }
}

} // namespace fg
