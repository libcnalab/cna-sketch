// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "app/Ui.hpp"

/// Asking the user for files. For every kind of file the program knows where the last one was, also the next time it runs.
namespace sketch::app::files
{
    struct Kind
    {
        std::string name;                    ///< for the user, as "Pictures"
        std::vector<std::string> extensions; ///< with the point; the first one is given to what is saved without one of them
        std::string place;                   ///< under what the directory is remembered
        /// What the user chooses from when it is opened, if these are several kinds: names and extensions, none for all files.
        std::vector<std::pair<std::string, std::vector<std::string>>> parts{};
    };
    [[nodiscard]] const Kind& models();
    [[nodiscard]] const Kind& components();
    [[nodiscard]] const Kind& pictures();
    [[nodiscard]] const Kind& programs();  ///< nothing is known about their names
    [[nodiscard]] const Kind& shortcuts();
    [[nodiscard]] const Kind& imports(); ///< what comes into the model that is open
    /// Where to begin for a kind of files, if the user wants that to be the same always, or nothing.
    [[nodiscard]] std::filesystem::path usualDirectory(const std::string& place);
    void setUsualDirectory(const std::string& place, const std::filesystem::path& directory);
    /// @param beside where to begin instead of where the last one was
    [[nodiscard]] std::optional<std::filesystem::path> askOpen(stage::Window& owner, const std::string& title, const Kind& kind, const std::filesystem::path& beside = {});
    [[nodiscard]] std::optional<std::filesystem::path> askSave(stage::Window& owner, const std::string& title, const Kind& kind, const std::string& name, const std::filesystem::path& beside = {});
    [[nodiscard]] std::optional<std::filesystem::path> askDirectory(stage::Window& owner, const std::string& title, const std::string& place);
}
