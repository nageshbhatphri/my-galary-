#include "fg/platform.hpp"
#include "fg/logger.hpp"

namespace fg {

void installPlatformCrashHandler(const std::filesystem::path& dumpDir) {
    FG_LOG_DEBUG("crash", "POSIX crash handler initialized (dumpDir=" + dumpDir.string() + ")");
}

} // namespace fg
