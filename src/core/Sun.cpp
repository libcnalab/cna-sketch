// SPDX-License-Identifier: MIT
#include "core/Sun.hpp"

namespace sketch
{
    namespace
    {
        constexpr double DEGREE = std::numbers::pi / 180;

        struct Day
        {
            double declination; ///< radians
            double equation;    ///< minutes by which the sun is ahead of the clock
        };
        Day dayOf(const Shadows& shadows)
        {
            static constexpr int before[] = {0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334};
            const int number = before[std::clamp(shadows.month, 1, 12) - 1] + shadows.day;
            // Spencer's series, for a year without a leap day.
            const double g = 2 * std::numbers::pi * (number - 1) / 365;
            return {0.006918 - 0.399912 * std::cos(g) + 0.070257 * std::sin(g) - 0.006758 * std::cos(2 * g) + 0.000907 * std::sin(2 * g) - 0.002697 * std::cos(3 * g) + 0.00148 * std::sin(3 * g),
                    229.18 * (0.000075 + 0.001868 * std::cos(g) - 0.032077 * std::sin(g) - 0.014615 * std::cos(2 * g) - 0.040849 * std::sin(2 * g))};
        }
    }

    Vec3 sunDirection(const Shadows& shadows)
    {
        const Day day = dayOf(shadows);
        const double solar = shadows.minute + day.equation + 4 * shadows.longitude - 60 * shadows.zone;
        const double hour = (solar / 4 - 180) * DEGREE, latitude = shadows.latitude * DEGREE;
        const double east = -std::cos(day.declination) * std::sin(hour);
        const double north = std::cos(latitude) * std::sin(day.declination) - std::sin(latitude) * std::cos(day.declination) * std::cos(hour);
        const double up = std::sin(latitude) * std::sin(day.declination) + std::cos(latitude) * std::cos(day.declination) * std::cos(hour);
        // North is turned clockwise away from the green axis.
        const double turn = -shadows.north * DEGREE;
        return normalized({east * std::cos(turn) - north * std::sin(turn), east * std::sin(turn) + north * std::cos(turn), up});
    }

    std::optional<std::pair<int, int>> sunriseAndSunset(const Shadows& shadows)
    {
        const Day day = dayOf(shadows);
        const double latitude = shadows.latitude * DEGREE;
        // Half a degree more than the horizon: refraction and the size of the sun.
        const double c = (std::sin(-0.833 * DEGREE) - std::sin(latitude) * std::sin(day.declination)) / (std::cos(latitude) * std::cos(day.declination));
        if (!(std::abs(c) < 1))
            return std::nullopt;
        const double half = std::acos(c) / DEGREE * 4, noon = 720 - day.equation - 4 * shadows.longitude + 60 * shadows.zone;
        return std::pair{static_cast<int>(std::lround(noon - half)), static_cast<int>(std::lround(noon + half))};
    }
}
