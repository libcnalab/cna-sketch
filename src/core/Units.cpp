// SPDX-License-Identifier: MIT
#include "core/Units.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>

namespace sketch
{
    namespace
    {
        constexpr double INCH = 25.4;

        std::string_view trimmed(std::string_view text)
        {
            while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
                text.remove_prefix(1);
            while (!text.empty() && (text.back() == ' ' || text.back() == '\t'))
                text.remove_suffix(1);
            return text;
        }

        std::string fixed(double value, int decimals)
        {
            char buffer[400];
            const auto end = std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::fixed, std::clamp(decimals, 0, 12)).ptr;
            std::string text(buffer, end);
            if (text.find_first_not_of("-0.") == std::string::npos && text.starts_with('-'))
                text.erase(0, 1);
            return text;
        }

        std::string_view suffix(Units::Length unit)
        {
            switch (unit)
            {
            case Units::Length::Millimeters: return " mm";
            case Units::Length::Centimeters: return " cm";
            case Units::Length::Meters: return " m";
            case Units::Length::Inches: return "\"";
            case Units::Length::Feet: return "'";
            case Units::Length::FeetAndInches: return "";
            }
            return "";
        }

        /// A plain number, a fraction, or both: "3", "3.5", "1/2", "3 1/2". No sign.
        std::optional<double> parseMixed(std::string_view text)
        {
            text = trimmed(text);
            const auto slash = text.find('/');
            if (slash == std::string_view::npos)
                return text.empty() || text.front() == '-' ? std::nullopt : parseNumber(text);
            const auto below = parseNumber(text.substr(slash + 1));
            auto above = trimmed(text.substr(0, slash));
            double whole = 0;
            if (const auto blank = above.find_last_of(" -"); blank != std::string_view::npos)
            {
                const auto w = parseNumber(above.substr(0, blank));
                if (!w)
                    return std::nullopt;
                whole = *w;
                above = above.substr(blank + 1);
            }
            const auto top = parseNumber(above);
            if (!top || !below || *below <= 0 || *top < 0 || whole < 0)
                return std::nullopt;
            return whole + *top / *below;
        }
    }

    Units usualUnits(Units::Length unit)
    {
        static constexpr int decimals[] = {0, 1, 3, 3, 3, 4};
        Units units;
        units.length = unit;
        units.decimals = decimals[static_cast<int>(unit)];
        return units;
    }

    double precisionOf(const Units& units)
    {
        return millimetersPer(units.length) * (units.length == Units::Length::FeetAndInches ? std::ldexp(1.0, -units.decimals) : std::pow(10.0, -units.decimals));
    }

    double millimetersPer(Units::Length unit)
    {
        switch (unit)
        {
        case Units::Length::Millimeters: return 1;
        case Units::Length::Centimeters: return 10;
        case Units::Length::Meters: return 1000;
        case Units::Length::Inches:
        case Units::Length::FeetAndInches: return INCH;
        case Units::Length::Feet: return 12 * INCH;
        }
        return 1;
    }

    std::string_view nameOf(Units::Length unit)
    {
        switch (unit)
        {
        case Units::Length::Millimeters: return "Millimeters";
        case Units::Length::Centimeters: return "Centimeters";
        case Units::Length::Meters: return "Meters";
        case Units::Length::Inches: return "Inches";
        case Units::Length::Feet: return "Feet";
        case Units::Length::FeetAndInches: return "Feet and Inches";
        }
        return "";
    }

    std::string formatNumber(double value, int decimals)
    {
        std::string text = fixed(value, decimals);
        if (text.find('.') != std::string::npos)
        {
            while (text.back() == '0')
                text.pop_back();
            if (text.back() == '.')
                text.pop_back();
        }
        return text;
    }

    std::string formatLength(double millimeters, const Units& units)
    {
        const double per = millimetersPer(units.length);
        if (units.length != Units::Length::FeetAndInches)
        {
            const std::string text = fixed(millimeters / per, units.decimals);
            const double step = std::pow(10.0, -units.decimals);
            const bool rounded = std::abs(std::round(millimeters / per / step) * step - millimeters / per) > 1e-4 * step + 1e-9;
            return (rounded ? "~ " : "") + text + (units.showsUnit ? std::string(suffix(units.length)) : "");
        }
        const int parts = 1 << std::clamp(units.decimals, 0, 6);
        const double exact = std::abs(millimeters) / INCH * parts;
        long long count = std::llround(exact);
        std::string text = std::abs(exact - static_cast<double>(count)) > 1e-3 ? "~ " : "";
        if (millimeters < 0 && count != 0)
            text += '-';
        const long long feet = count / (12LL * parts);
        count -= feet * 12 * parts;
        const long long inches = count / parts;
        long long top = count % parts, below = parts;
        while (top != 0 && top % 2 == 0)
        {
            top /= 2;
            below /= 2;
        }
        if (feet != 0)
            text += std::to_string(feet) + "'";
        if (inches != 0 || top != 0 || feet == 0)
        {
            if (feet != 0)
                text += ' ';
            if (inches != 0 || top == 0)
                text += std::to_string(inches);
            if (top != 0)
                text += (inches != 0 ? " " : "") + std::to_string(top) + "/" + std::to_string(below);
            text += '"';
        }
        return text;
    }

    std::string formatArea(double squareMillimeters, const Units& units)
    {
        const bool feet = units.length == Units::Length::FeetAndInches || units.length == Units::Length::Feet;
        const bool large = !feet && units.length != Units::Length::Inches && std::abs(squareMillimeters) >= 1e5; // no square metre in millimetres
        const double per = feet ? 12 * INCH : large ? 1000 : millimetersPer(units.length);
        const std::string_view unit = large ? " m²" : feet ? " ft²" : units.length == Units::Length::Inches ? " in²" : suffix(units.length);
        return fixed(squareMillimeters / (per * per), std::max(units.decimals, 2)) + std::string(unit) + (unit.ends_with("²") ? "" : "²");
    }

    std::string formatVolume(double cubicMillimeters, const Units& units)
    {
        const bool feet = units.length == Units::Length::FeetAndInches || units.length == Units::Length::Feet;
        const bool large = !feet && units.length != Units::Length::Inches && std::abs(cubicMillimeters) >= 1e7;
        const double per = feet ? 12 * INCH : large ? 1000 : millimetersPer(units.length);
        const std::string_view unit = large ? " m³" : feet ? " ft³" : units.length == Units::Length::Inches ? " in³" : suffix(units.length);
        return fixed(cubicMillimeters / (per * per * per), std::max(units.decimals, 2)) + std::string(unit) + (unit.ends_with("³") ? "" : "³");
    }

    std::string formatAngle(double radians, const Units& units) 
    {
        const double degrees = radians * 180 / std::numbers::pi, step = std::pow(10.0, -units.angleDecimals);
        return (std::abs(std::round(degrees / step) * step - degrees) > 1e-3 * step + 1e-9 ? "~ " : "") + fixed(degrees, units.angleDecimals) + "°";
    }

    std::optional<double> parseNumber(std::string_view text)
    {
        text = trimmed(text);
        if (text.starts_with('+'))
            text.remove_prefix(1);
        double value = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, std::chars_format::fixed);
        if (text.empty() || error != std::errc() || end != text.data() + text.size() || !std::isfinite(value))
            return std::nullopt;
        return value;
    }

    std::optional<double> parseLength(std::string_view text, const Units& units)
    {
        text = trimmed(text);
        if (text.starts_with('~'))
            text = trimmed(text.substr(1));
        double sign = 1;
        if (text.starts_with('-') || text.starts_with('+'))
        {
            sign = text.front() == '-' ? -1 : 1;
            text = trimmed(text.substr(1));
        }
        if (text.empty())
            return std::nullopt;
        std::string lower(text);
        std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); });
        std::string_view rest = lower;
        // Feet, inches or both.
        if (const auto feet = rest.find('\''); feet != std::string_view::npos)
        {
            const auto f = parseMixed(rest.substr(0, feet));
            rest = trimmed(rest.substr(feet + 1));
            if (!f)
                return std::nullopt;
            double inches = 0;
            if (!rest.empty())
            {
                if (rest.ends_with('"'))
                    rest.remove_suffix(1);
                const auto i = parseMixed(rest);
                if (!i)
                    return std::nullopt;
                inches = *i;
            }
            return sign * (*f * 12 + inches) * INCH;
        }
        static constexpr std::pair<std::string_view, double> KNOWN[] = {{"mm", 1}, {"cm", 10}, {"km", 1e6}, {"m", 1000}, {"\"", INCH}, {"in", INCH}, {"ft", 12 * INCH}, {"yd", 36 * INCH}};
        for (const auto& [unit, per] : KNOWN)
            if (rest.ends_with(unit))
            {
                rest.remove_suffix(unit.size());
                const auto value = parseMixed(rest);
                return value ? std::optional(sign * *value * per) : std::nullopt;
            }
        const auto value = parseMixed(rest);
        return value ? std::optional(sign * *value * millimetersPer(units.length)) : std::nullopt;
    }

    std::vector<std::string> splitList(std::string_view text)
    {
        std::vector<std::string> parts;
        // A semicolon separates where there is one; then a comma may belong to nothing else but a list, too.
        for (std::size_t from = 0; from <= text.size();)
        {
            const auto to = std::min(text.find_first_of(",;", from), text.size());
            parts.emplace_back(trimmed(text.substr(from, to - from)));
            from = to + 1;
        }
        return parts;
    }
}
