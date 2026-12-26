// SPDX-License-Identifier: MIT
#include "core/Colors.hpp"

#include <algorithm>
#include <cmath>

namespace sketch
{
    namespace
    {
        double turned(double h) { return h - 360 * std::floor(h / 360); }
        std::uint8_t byte(double part) { return static_cast<std::uint8_t>(std::lround(std::clamp(part, 0.0, 1.0) * 255)); }
        struct Range
        {
            double r, g, b, high, low, hue;
        };
        Range rangeOf(Color c)
        {
            const double r = c.r / 255.0, g = c.g / 255.0, b = c.b / 255.0, high = std::max({r, g, b}), low = std::min({r, g, b}), d = high - low;
            double hue = 0;
            if (d > 0)
                hue = high == r ? (g - b) / d : high == g ? 2 + (b - r) / d : 4 + (r - g) / d;
            return {r, g, b, high, low, turned(hue * 60)};
        }
        /// A pure hue with a chroma, on top of a least part.
        Color made(double hue, double chroma, double least, std::uint8_t alpha)
        {
            const double h = turned(hue) / 60, x = chroma * (1 - std::abs(std::fmod(h, 2) - 1));
            double r = 0, g = 0, b = 0;
            switch (static_cast<int>(h))
            {
            case 0: r = chroma, g = x; break;
            case 1: r = x, g = chroma; break;
            case 2: g = chroma, b = x; break;
            case 3: g = x, b = chroma; break;
            case 4: r = x, b = chroma; break;
            default: r = chroma, b = x; break;
            }
            return {byte(r + least), byte(g + least), byte(b + least), alpha};
        }
    }

    Hls toHls(Color c)
    {
        const Range x = rangeOf(c);
        const double l = (x.high + x.low) / 2, room = 1 - std::abs(2 * l - 1);
        return {x.hue, l, room > 0 ? std::min(1.0, (x.high - x.low) / room) : 0};
    }
    Color fromHls(Hls c, std::uint8_t alpha)
    {
        const double l = std::clamp(c.l, 0.0, 1.0), chroma = (1 - std::abs(2 * l - 1)) * std::clamp(c.s, 0.0, 1.0);
        return made(c.h, chroma, l - chroma / 2, alpha);
    }
    Hsb toHsb(Color c)
    {
        const Range x = rangeOf(c);
        return {x.hue, x.high > 0 ? (x.high - x.low) / x.high : 0, x.high};
    }
    Color fromHsb(Hsb c, std::uint8_t alpha)
    {
        const double b = std::clamp(c.b, 0.0, 1.0), chroma = b * std::clamp(c.s, 0.0, 1.0);
        return made(c.h, chroma, b - chroma, alpha);
    }

    void tint(Image& image, Color from, Color to, bool colorize)
    {
        const Hls a = toHls(from), b = toHls(to);
        // Gray has no hue that could be turned away from.
        const double turn = a.s < 0.02 || b.s < 0.02 ? 0 : b.h - a.h;
        for (std::size_t i = 0; i + 3 < image.rgba.size(); i += 4)
        {
            std::uint8_t* p = &image.rgba[i];
            Hls c = toHls({p[0], p[1], p[2], 255});
            const bool gray = c.s < 0.02 || a.s < 0.02;
            c.h = colorize || gray ? b.h : c.h + turn;
            c.s = colorize ? b.s : c.s + b.s - a.s;
            c.l += b.l - a.l;
            const Color now = fromHls(c);
            p[0] = now.r;
            p[1] = now.g;
            p[2] = now.b;
        }
    }

    void tint(Image& image, const Material& material)
    {
        if (material.isTinted())
            tint(image, *material.base, material.color, material.colorize);
    }
}
