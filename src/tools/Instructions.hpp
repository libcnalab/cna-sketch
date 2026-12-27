// SPDX-License-Identifier: MIT
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "tools/Tool.hpp"

namespace sketch
{
    /// How to work with a tool, for somebody who holds it for the first time.
    struct Instructions
    {
        std::string what; ///< for what it is
        std::vector<std::string> steps;
        std::vector<std::pair<std::string, std::string>> keys;  ///< to be held or pressed, and what they do
        std::vector<std::pair<std::string, std::string>> typed; ///< examples of what can be typed, and what it means
    };
    [[nodiscard]] const Instructions& instructionsFor(ToolKind kind);
}
