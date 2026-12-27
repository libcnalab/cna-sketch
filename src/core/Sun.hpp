// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/Model.hpp"

namespace sketch
{
    /// The direction towards the sun, of length 1; below the horizon z is negative. The green axis points north, turned
    /// by Shadows::north. Good to about half a degree, which is more than a shadow in a model needs.
    [[nodiscard]] Vec3 sunDirection(const Shadows& shadows);
    /// Minutes after midnight, local time; nothing where the sun does not rise or set on that day.
    [[nodiscard]] std::optional<std::pair<int, int>> sunriseAndSunset(const Shadows& shadows);

    /// "13:30", from minutes after midnight, and back; "1:30 pm", "1330" and "13.30" are understood, too.
    [[nodiscard]] std::string formatClock(int minute);
    [[nodiscard]] std::optional<int> parseClock(std::string_view text);
    /// "Nov 8", and back to month and day; "8 November", "11/8" (the month first) and "8. 11." (the day first), too.
    [[nodiscard]] std::string formatDay(int month, int day);
    [[nodiscard]] std::optional<std::pair<int, int>> parseDay(std::string_view text);
}
