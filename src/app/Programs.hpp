// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <vector>

/// Other programs. They are called without a shell, so that names are only names.
namespace sketch::app::programs
{
    struct Outcome
    {
        bool isThere = false;
        int code = -1;
        std::string words; ///< what it has written
    };
    /// Waits until it has ended.
    Outcome run(std::vector<std::string> words);
    /// Leaves it to itself. False if it cannot be started.
    bool start(std::vector<std::string> words);
    [[nodiscard]] long ownNumber();
    [[nodiscard]] bool isRunning(long process);
}
