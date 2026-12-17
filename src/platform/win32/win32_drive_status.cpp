#include "fg/platform.hpp"

#include <windows.h>

namespace fg {

namespace {

class Win32DriveStatusProvider final : public IDriveStatusProvider {
public:
    FolderStatus checkFolderStatus(const std::filesystem::path& path) const override {
        std::error_code ec;
        if (std::filesystem::exists(path, ec) && std::filesystem::is_directory(path, ec)) {
            return FolderStatus::Ok;
        }

        // Distinguish disconnected drive/volume (Offline) vs deleted folder on mounted drive (Missing)
        const std::filesystem::path root = path.root_path();
        if (!root.empty()) {
            const UINT driveType = GetDriveTypeW(root.wstring().c_str());
            if (driveType == DRIVE_UNKNOWN || driveType == DRIVE_NO_ROOT_DIR) {
                return FolderStatus::Offline;
            }
            DWORD serial = 0;
            if (!GetVolumeInformationW(root.wstring().c_str(), nullptr, 0, &serial, nullptr, nullptr, nullptr, 0)) {
                return FolderStatus::Offline;
            }
        }
        return FolderStatus::Missing;
    }
};

} // namespace

std::unique_ptr<IDriveStatusProvider> createPlatformDriveStatusProvider() {
    return std::make_unique<Win32DriveStatusProvider>();
}

} // namespace fg
