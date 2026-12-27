// SPDX-License-Identifier: MIT
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace sketch
{
    /// How lengths are shown and what a number without a unit means.
    struct Units
    {
        enum class Length { Millimeters, Centimeters, Meters, Inches, Feet, FeetAndInches };
        Length length = Length::Millimeters;
        int decimals = 0;      ///< of a length; for feet and inches the fractions are 1 / 2^decimals inch
        int angleDecimals = 1; ///< of degrees
        double lengthStep = 0; ///< what is drawn by hand has lengths that are multiples of this, in millimetres; 0: any length
        double angleStep = 15; ///< the angles that catch on the disc of a protractor, in degrees; 0: none
        bool showsUnit = true; ///< whether lengths are shown with their unit
        friend bool operator==(const Units&, const Units&) = default;
    };

    /// With as many decimals as one has use for in a drawing.
    [[nodiscard]] Units usualUnits(Units::Length unit);
    [[nodiscard]] double millimetersPer(Units::Length unit);
    /// The smallest difference between two lengths that can be seen when they are shown, in millimetres.
    [[nodiscard]] double precisionOf(const Units& units);
    [[nodiscard]] std::string_view nameOf(Units::Length unit);

    /// "1200 mm", with "~" in front when the shown number is rounded.
    [[nodiscard]] std::string formatLength(double millimeters, const Units& units);
    [[nodiscard]] std::string formatArea(double squareMillimeters, const Units& units);
    [[nodiscard]] std::string formatVolume(double cubicMillimeters, const Units& units);
    [[nodiscard]] std::string formatAngle(double radians, const Units& units);
    /// A number without superfluous zeros.
    [[nodiscard]] std::string formatNumber(double value, int decimals);

    /// "300", "2.5m", "-10cm", "5'", "3\"", "5' 3 1/2\"", "1/2"; nothing if the text is none of these.
    [[nodiscard]] std::optional<double> parseLength(std::string_view text, const Units& units);
    /// Parts of "300, 200" or "300;200".
    [[nodiscard]] std::vector<std::string> splitList(std::string_view text);
    [[nodiscard]] std::optional<double> parseNumber(std::string_view text);
}
