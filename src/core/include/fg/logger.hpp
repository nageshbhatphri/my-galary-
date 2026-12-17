#pragma once

#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <string_view>

namespace fg {

enum class LogLevel : int {
    Debug = 0,
    Info = 1,
    Warn = 2,
    Error = 3
};

class Logger {
public:
    static Logger& instance();

    void configure(const std::filesystem::path& logFilePath,
                   LogLevel minLevel = LogLevel::Info,
                   size_t maxBytes = 5 * 1024 * 1024);

    void setMinLevel(LogLevel level);
    LogLevel minLevel() const;

    void log(LogLevel level, std::string_view component, std::string_view message);
    void flush();
    std::filesystem::path logFilePath() const;

private:
    Logger() = default;
    ~Logger();
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    void rotateIfNeededLocked();

    mutable std::mutex mutex_;
    std::filesystem::path path_;
    std::ofstream stream_;
    LogLevel minLevel_ = LogLevel::Info;
    size_t maxBytes_ = 5 * 1024 * 1024;
    size_t currentBytes_ = 0;
};

} // namespace fg

#define FG_LOG_DEBUG(comp, msg) ::fg::Logger::instance().log(::fg::LogLevel::Debug, (comp), (msg))
#define FG_LOG_INFO(comp, msg)  ::fg::Logger::instance().log(::fg::LogLevel::Info, (comp), (msg))
#define FG_LOG_WARN(comp, msg)  ::fg::Logger::instance().log(::fg::LogLevel::Warn, (comp), (msg))
#define FG_LOG_ERROR(comp, msg) ::fg::Logger::instance().log(::fg::LogLevel::Error, (comp), (msg))
