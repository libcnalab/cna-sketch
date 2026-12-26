// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <string>

namespace sketch::app
{
    /// A file or directory of the program among the settings of the user.
    [[nodiscard]] std::filesystem::path configurationFile(const std::filesystem::path& name);
    [[nodiscard]] std::string utf8(const std::filesystem::path& path);

    /// What the user has chosen for the program, not for a model. It is kept until the next time.
    namespace settings
    {
        [[nodiscard]] std::string get(const std::string& name, const std::string& otherwise = {});
        void set(const std::string& name, const std::string& value);
    }
}
