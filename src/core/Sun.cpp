// SPDX-License-Identifier: MIT
#include "core/Sun.hpp"

#include <array>
#include <string>
#include <vector>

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

    namespace
    {
        constexpr std::array<const char*, 12> MONTHS{"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        constexpr std::array<int, 12> DAYS{31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

        /// The numbers in a text, and its letters in small ones.
        std::pair<std::vector<int>, std::string> partsOf(std::string_view text)
        {
            std::vector<int> numbers;
            std::string letters;
            bool inside = false;
            for (const char c : text)
            {
                const bool digit = c >= '0' && c <= '9';
                if (digit && !inside)
                    numbers.push_back(0);
                if (digit)
                    numbers.back() = std::min(numbers.back() * 10 + (c - '0'), 100000);
                if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
                    letters += static_cast<char>(c | 0x20);
                inside = digit;
            }
            return {numbers, letters};
        }
    }

    std::string formatClock(int minute) { return std::to_string(minute / 60) + (minute % 60 < 10 ? ":0" : ":") + std::to_string(minute % 60); }

    std::optional<int> parseClock(std::string_view text)
    {
        auto [numbers, letters] = partsOf(text);
        const bool am = letters == "am" || letters == "a", pm = letters == "pm" || letters == "p";
        if (numbers.empty() || numbers.size() > 2 || (!letters.empty() && !am && !pm))
            return std::nullopt;
        if (numbers.size() == 1)
            numbers = numbers[0] >= 100 ? std::vector{numbers[0] / 100, numbers[0] % 100} : std::vector{numbers[0], 0};
        if (am || pm)
        {
            if (numbers[0] < 1 || numbers[0] > 12)
                return std::nullopt;
            numbers[0] = numbers[0] % 12 + (pm ? 12 : 0);
        }
        return numbers[0] < 24 && numbers[1] < 60 ? std::optional(numbers[0] * 60 + numbers[1]) : std::nullopt;
    }

    std::string formatDay(int month, int day) { return std::string(MONTHS[static_cast<std::size_t>(std::clamp(month, 1, 12) - 1)]) + " " + std::to_string(day); }

    std::optional<std::pair<int, int>> parseDay(std::string_view text)
    {
        const auto [numbers, letters] = partsOf(text);
        int month = 0, day = 0;
        if (letters.empty() && numbers.size() == 2)
        {
            const bool dayFirst = text.find('.') != std::string_view::npos;
            month = numbers[dayFirst ? 1 : 0];
            day = numbers[dayFirst ? 0 : 1];
        }
        else if (letters.size() >= 3 && numbers.size() == 1)
        {
            day = numbers[0];
            for (std::size_t m = 0; m < MONTHS.size(); ++m)
                if (letters[0] == (MONTHS[m][0] | 0x20) && letters[1] == MONTHS[m][1] && letters[2] == MONTHS[m][2])
                    month = static_cast<int>(m) + 1;
        }
        return month >= 1 && month <= 12 && day >= 1 && day <= DAYS[static_cast<std::size_t>(month - 1)] ? std::optional(std::pair{month, day}) : std::nullopt;
    }
}
