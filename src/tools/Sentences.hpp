// SPDX-License-Identifier: MIT
#pragma once

#include <string>

namespace sketch
{
    /// What an entry of a menu does, for the status line; empty if its name says it all. The menu that it is in tells entries
    /// apart that are called alike: "Hide" is one thing, "Unhide" > "All" another.
    [[nodiscard]] std::string sentenceFor(const std::string& menu, const std::string& entry);
}
