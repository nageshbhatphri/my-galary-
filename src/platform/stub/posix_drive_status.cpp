#include "fg/platform.hpp"

namespace fg {

namespace {

class PosixDriveStatusProvider final : public IDriveStatusProvider {
public:
    FolderStatus checkFolderStatus(const std::filesystem::path& path) const override {
        std::error_code ec;
        if (std::filesystem::exists(path, ec) && std::filesystem::is_directory(path, ec)) {
            return FolderStatus::Ok;
        }
        return FolderStatus::Missing;
    }
};

} // namespace

std::unique_ptr<IDriveStatusProvider> createPlatformDriveStatusProvider() {
    return std::make_unique<PosixDriveStatusProvider>();
}

} // namespace fg
