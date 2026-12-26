// SPDX-License-Identifier: MIT
#pragma once

#include <filesystem>

#include "core/Model.hpp"

/// Texts as bodies, from the outlines of the letters of a font.
namespace sketch::lettering
{
    struct Style
    {
        std::string name; ///< as "Bold"
        std::filesystem::path file;
        int index = 0; ///< in the file
    };
    struct Family
    {
        std::string name;
        std::vector<Style> styles; ///< the usual one first
    };
    /// The fonts of the system, by name. Looked for once, which may take a second.
    [[nodiscard]] const std::vector<Family>& families();

    struct Options
    {
        std::string text;
        Style font;
        enum class Align : std::uint8_t { Left, Center, Right } align = Align::Left;
        double height = 250; ///< of a capital letter
        bool filled = true;
        double depth = 50; ///< 0: flat. For filled ones only
    };
    /// The text lies on the ground with its beginning at the origin, and sticks to faces.
    /// Throws std::runtime_error with a sentence for the user.
    [[nodiscard]] Model make(const Options& options);
}
