// SPDX-License-Identifier: MIT
#include "app/Configuration.hpp"

#include <cstdlib>

namespace sketch::app
{
    std::filesystem::path configurationFile(const std::filesystem::path& name)
    {
#if defined(_WIN32)
        const char* base = std::getenv("APPDATA");
        const std::filesystem::path directory = base != nullptr ? base : ".";
#elif defined(__APPLE__)
        const char* home = std::getenv("HOME");
        const std::filesystem::path directory = std::filesystem::path(home != nullptr ? home : ".") / "Library/Application Support";
#else
        const char *base = std::getenv("XDG_CONFIG_HOME"), *home = std::getenv("HOME");
        const std::filesystem::path directory = base != nullptr && *base != 0 ? std::filesystem::path(base) : std::filesystem::path(home != nullptr ? home : ".") / ".config";
#endif
        return directory / "cna-sketch" / name;
    }

    std::string utf8(const std::filesystem::path& path)
    {
        const auto text = path.u8string();
        return {text.begin(), text.end()};
    }
}
