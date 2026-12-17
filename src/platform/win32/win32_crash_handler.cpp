#include "fg/platform.hpp"
#include "fg/logger.hpp"

#include <windows.h>
#include <dbghelp.h>
#include <chrono>
#include <filesystem>

namespace fg {

namespace {

std::filesystem::path gDumpDir;

LONG WINAPI unhandledSehFilter(EXCEPTION_POINTERS* exInfo) {
    std::error_code ec;
    std::filesystem::create_directories(gDumpDir, ec);

    const auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const std::filesystem::path dumpPath = gDumpDir / ("crash_" + std::to_string(now) + ".dmp");

    HANDLE hFile = CreateFileW(
        dumpPath.wstring().c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);

    if (hFile != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mdei{};
        mdei.ThreadId = GetCurrentThreadId();
        mdei.ExceptionPointers = exInfo;
        mdei.ClientPointers = FALSE;
        MiniDumpWriteDump(
            GetCurrentProcess(),
            GetCurrentProcessId(),
            hFile,
            MiniDumpNormal,
            exInfo ? &mdei : nullptr,
            nullptr,
            nullptr);
        CloseHandle(hFile);
    }

    FG_LOG_ERROR("crash", "Unhandled SEH exception captured. Minidump written to: " + dumpPath.string());
    Logger::instance().flush();
    return EXCEPTION_EXECUTE_HANDLER;
}

} // namespace

void installPlatformCrashHandler(const std::filesystem::path& dumpDir) {
    gDumpDir = dumpDir;
    SetUnhandledExceptionFilter(unhandledSehFilter);
}

} // namespace fg
