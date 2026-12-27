// SPDX-License-Identifier: MIT
#pragma once

#include <string>

#include "core/Math.hpp"
#include "core/Model.hpp"

/// What reading and writing of DXF files have in common.
namespace sketch::dxf
{
    /// One of the 255 numbered colours; 7 is black or white, whatever is seen better, and white here.
    [[nodiscard]] Color colorOf(int number);
    /// The number of the colour that is nearest; never 7.
    [[nodiscard]] int nearestTo(Color color);
    /// The directions in which something flat is drawn that looks along a normal.
    [[nodiscard]] Transform frameOf(Vec3 normal);
}
