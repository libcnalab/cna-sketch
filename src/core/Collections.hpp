// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>

#include "core/File.hpp"

/// Collections of the user: directories with one file for every material (.cskm), component (.csk) or style (.csks).
namespace sketch::collections
{
    /// The name of a file without its ending, for showing it.
    [[nodiscard]] std::string nameOf(const std::filesystem::path& path);
    /// The files of one kind in a directory, by name; none if it cannot be read.
    [[nodiscard]] std::vector<std::filesystem::path> filesOf(const std::filesystem::path& directory, const std::string& extension);
    [[nodiscard]] std::vector<std::filesystem::path> directoriesOf(const std::filesystem::path& directory);
    /// A path in the directory for something of that name: what file systems do not like is replaced, and nothing that is
    /// there is written over.
    [[nodiscard]] std::filesystem::path freePath(const std::filesystem::path& directory, const std::string& name, const std::string& extension);

    /// Lists of paths, one in a line.
    [[nodiscard]] std::vector<std::filesystem::path> readList(const std::filesystem::path& file);
    void writeList(const std::filesystem::path& file, const std::vector<std::filesystem::path>& paths);
}
