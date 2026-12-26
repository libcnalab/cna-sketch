// SPDX-License-Identifier: MIT
#pragma once

#include "core/Model.hpp"

namespace sketch
{
    /// The direction towards the sun, of length 1; below the horizon z is negative. The green axis points north, turned
    /// by Shadows::north. Good to about half a degree, which is more than a shadow in a model needs.
    [[nodiscard]] Vec3 sunDirection(const Shadows& shadows);
    /// Minutes after midnight, local time; nothing where the sun does not rise or set on that day.
    [[nodiscard]] std::optional<std::pair<int, int>> sunriseAndSunset(const Shadows& shadows);
}
