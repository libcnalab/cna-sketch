// SPDX-License-Identifier: MIT
#pragma once

#include <functional>

#include "core/Image.hpp"

/// Surfaces that are computed: every picture is a function of the place in it, and goes on at its borders.
namespace sketch::textures
{
    /// Parts from 0 to 255; what is beyond is cut off when it becomes a pixel.
    struct Shade
    {
        double r = 0, g = 0, b = 0, a = 255;
    };
    /// u to the right, v downwards, both from 0 to 1.
    using Painter = std::function<Shade(double u, double v)>;

    struct Recipe
    {
        const char *group, *name;
        double width, height; ///< of one tile, in millimetres
        Painter painter;
        std::uint8_t alpha = 255; ///< of the material, for what one sees through
    };
    [[nodiscard]] const std::vector<Recipe>& recipes();
    /// The mean colour of the picture, from some thousand places in it.
    [[nodiscard]] Color meanOf(const Painter& painter);
    /// @param finer how many places are looked at for one pixel, in each direction
    [[nodiscard]] Image paint(const Painter& painter, int size, int finer = 1);
}
