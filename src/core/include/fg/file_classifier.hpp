#pragma once

#include "fg/types.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace fg {

class FileClassifier {
public:
    static MediaType classifyExtension(std::string_view extLowerWithOrWithoutDot);
    static bool isSupportedMedia(const std::filesystem::path& path);
    static std::string toLowerAscii(std::string_view s);
    static std::string normalizePath(const std::filesystem::path& path);
    static bool pathsEqual(std::string_view a, std::string_view b);
    static bool isSubpathOf(std::string_view child, std::string_view parent);
};

} // namespace fg
