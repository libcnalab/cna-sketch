// SPDX-License-Identifier: MIT
#pragma once

#include "core/Image.hpp"

/// Colours as people choose them, and pictures in another colour.
namespace sketch
{
    /// Hue in degrees, the rest from 0 to 1.
    struct Hls
    {
        double h = 0, l = 0, s = 0;
    };
    struct Hsb
    {
        double h = 0, s = 0, b = 0;
    };
    [[nodiscard]] Hls toHls(Color c);
    [[nodiscard]] Color fromHls(Hls c, std::uint8_t alpha = 255);
    [[nodiscard]] Hsb toHsb(Color c);
    [[nodiscard]] Color fromHsb(Hsb c, std::uint8_t alpha = 255);

    /// A picture whose mean colour was @p from, in the colour @p to: hue, lightness and saturation of every pixel go as far
    /// as those of the mean. With @p colorize every pixel gets the hue of @p to, so that there is one hue only.
    void tint(Image& image, Color from, Color to, bool colorize);
    /// The picture of a material as it is shown.
    void tint(Image& image, const Material& material);
}
