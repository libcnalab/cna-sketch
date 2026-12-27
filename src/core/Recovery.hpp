// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <functional>
#include <vector>

#include "core/File.hpp"

/// Copies of what is not saved yet, for the case that the program or the computer stops. Each running program has one of its own.
namespace sketch::recovery
{
    struct Found
    {
        std::filesystem::path file;   ///< the copy, a model like others
        std::filesystem::path origin; ///< where the model was opened from or saved to; empty if nowhere yet
        std::filesystem::file_time_type when;
    };
    /// @param process the number of the running program
    void keep(const std::filesystem::path& directory, long process, const file::Contents& contents, const std::filesystem::path& origin);
    void drop(const std::filesystem::path& directory, long process);
    void drop(const Found& found);
    /// What programs have left that do not run any more; the latest first.
    [[nodiscard]] std::vector<Found> find(const std::filesystem::path& directory, const std::function<bool(long process)>& isRunning);
}
