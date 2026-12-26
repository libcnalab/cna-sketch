// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>
#include <string>
#include <vector>

/// Hands files to the printing system, which is CUPS on Linux and macOS. CNAUI has nothing for this.
namespace sketch::app::printing
{
    /// The names of the printers; empty if there are none or if they cannot be asked for.
    [[nodiscard]] std::vector<std::string> printers();
    /// @param printer empty for the usual one
    /// @param paper as CUPS calls it, "A4"
    /// Throws std::runtime_error with a sentence for the user when it is not accepted.
    void send(const std::filesystem::path& file, const std::string& printer, const std::string& paper, const std::string& title, int copies);
}
