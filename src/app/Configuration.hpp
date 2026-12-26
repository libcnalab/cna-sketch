// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <string>

namespace sketch::app
{
    /// A file or directory of the program among the settings of the user.
    [[nodiscard]] std::filesystem::path configurationFile(const std::filesystem::path& name);
    [[nodiscard]] std::string utf8(const std::filesystem::path& path);
}
