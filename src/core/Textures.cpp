// SPDX-License-Identifier: MIT
#include "core/Textures.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numbers>

namespace sketch::textures
{
    namespace
    {
        constexpr double PI = std::numbers::pi;
        constexpr Shade CLEAR{0, 0, 0, 0};

        Shade operator*(Shade s, double f) { return {s.r * f, s.g * f, s.b * f, s.a}; }
        Shade mix(Shade a, Shade b, double t)
        {
            t = std::clamp(t, 0.0, 1.0);
            return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
        }
        double step(double from, double to, double x)
        {
            const double t = std::clamp((x - from) / (to - from), 0.0, 1.0);
            return t * t * (3 - 2 * t);
        }
        double fract(double x) { return x - std::floor(x); }
        int whole(double x) { return static_cast<int>(std::floor(x)); }
        int wrapped(int i, int n) { return ((i % n) + n) % n; }
        /// How far from the middle of a cell, 0 to 1.
        double off(double x) { return std::abs(fract(x) - 0.5) * 2; }
        double wave(double x) { return 0.5 + 0.5 * std::sin(2 * PI * x); }

        /// The same number from 0 to 1 for the same place, whatever the machine.
        double random(int x, int y, int seed)
        {
            auto h = static_cast<std::uint32_t>(x) * 374761393U + static_cast<std::uint32_t>(y) * 668265263U + static_cast<std::uint32_t>(seed) * 2147483647U;
            h = (h ^ (h >> 13U)) * 1274126177U;
            return static_cast<double>((h ^ (h >> 16U)) & 0xffffffU) / 0xffffffU;
        }
        /// Smooth noise that goes on at the borders of the picture: so many cells of it fit into one.
        double noise(double u, double v, int across, int down, int seed)
        {
            const double x = u * across, y = v * down;
            const int x0 = whole(x), y0 = whole(y);
            const double fx = step(0, 1, x - x0), fy = step(0, 1, y - y0);
            const auto at = [&](int i, int k) { return random(wrapped(i, across), wrapped(k, down), seed); };
            return std::lerp(std::lerp(at(x0, y0), at(x0 + 1, y0), fx), std::lerp(at(x0, y0 + 1), at(x0 + 1, y0 + 1), fx), fy);
        }
        double clouds(double u, double v, int cells, int seed) { return 0.5 * noise(u, v, cells, cells, seed) + 0.3 * noise(u, v, cells * 2, cells * 2, seed + 1) + 0.2 * noise(u, v, cells * 4, cells * 4, seed + 2); }

        /// Which of many scattered points is nearest, and how much nearer than the next one.
        struct Near
        {
            double distance = 9, second = 9;
            int x = 0, y = 0;
            double dx = 0, dy = 0;
            [[nodiscard]] double border() const { return second - distance; }
        };
        Near nearest(double u, double v, int across, int down, int seed, double loose = 1)
        {
            const double x = u * across, y = v * down;
            const int cx = whole(x), cy = whole(y);
            Near best;
            for (int j = cy - 1; j <= cy + 1; ++j)
                for (int i = cx - 1; i <= cx + 1; ++i)
                {
                    const int wi = wrapped(i, across), wj = wrapped(j, down);
                    const double dx = x - i - 0.5 - (random(wi, wj, seed) - 0.5) * loose, dy = y - j - 0.5 - (random(wi, wj, seed + 1) - 0.5) * loose, d = std::hypot(dx, dy);
                    if (d < best.distance)
                        best = {d, best.distance, wi, wj, dx, dy};
                    else
                        best.second = std::min(best.second, d);
                }
            return best;
        }

        // ---- masonry -------------------------------------------------------------------------------
        enum class Bond { Running, Stack, Third };
        Painter bricks(Shade brick, Shade joint, int rows, int perRow, Bond bond = Bond::Running, double spread = 0.25, double gap = 0.07, Shade other = {}, double others = 0)
        {
            return [=](double u, double v) {
                const int row = whole(v * rows);
                const double shift = bond == Bond::Running ? (row % 2) * 0.5 : bond == Bond::Third ? (row % 3) / 3.0 : 0;
                const double x = u * perRow + shift, fx = fract(x), fy = fract(v * rows), narrow = gap * perRow / rows;
                const double wobble = 0.35 * gap * (noise(u, v, rows * 4, rows * 4, 77) - 0.5);
                if (fy < gap + wobble || fx < narrow + wobble)
                    return joint * (0.9 + 0.14 * noise(u, v, 64, 64, 5));
                const int column = wrapped(whole(x), perRow);
                const Shade base = random(column, row, 13) < others ? other : brick;
                const double edge = std::min({step(gap, gap * 2.2, fy), step(narrow, narrow * 2.2, fx)});
                return base * ((1 - spread + spread * 1.3 * random(column, row, 3) + 0.16 * clouds(u, v, 24, 9) - 0.08) * (0.86 + 0.14 * edge));
            };
        }
        /// Blocks of many lengths in rows of several heights.
        Painter ashlar(std::vector<Shade> stones, Shade joint, std::vector<double> heights, int perRow, double gap)
        {
            double sum = 0;
            for (double& h : heights)
                sum += h, h = sum;
            for (double& h : heights)
                h /= sum;
            return [=](double u, double v) {
                std::size_t row = 0;
                while (row + 1 < heights.size() && v >= heights[row])
                    ++row;
                const double top = row == 0 ? 0 : heights[row - 1], y = v - top, high = heights[row] - top;
                const int r = static_cast<int>(row);
                const double x = u * perRow + random(r, 1, 31) * perRow;
                const int c = whole(x);
                // Every joint is a little beside its place.
                const auto jointAt = [&](int i) { return i + 0.55 * (random(wrapped(i, perRow), r, 32) - 0.5); };
                int cell = c;
                if (x < jointAt(c))
                    --cell;
                else if (x >= jointAt(c + 1))
                    ++cell;
                const double left = (x - jointAt(cell)) / perRow, right = (jointAt(cell + 1) - x) / perRow, border = std::min({left, right, y, high - y});
                const double rough = gap * (0.6 + 0.8 * noise(u, v, 32, 32, 34));
                const int id = wrapped(cell, perRow);
                if (border < rough)
                    return joint * (0.85 + 0.2 * noise(u, v, 48, 48, 33));
                const Shade stone = stones[static_cast<std::size_t>(random(id, r, 35) * 0.999 * static_cast<double>(stones.size()))];
                return stone * ((0.82 + 0.18 * random(id, r, 36) + 0.22 * (clouds(u, v, 14, 37) - 0.5)) * (0.72 + 0.28 * step(rough, rough * 3, border)));
            };
        }
        Painter fieldstone(std::vector<Shade> stones, Shade joint, int across, int down, double gap, int seed)
        {
            return [=](double u, double v) {
                const double du = 0.012 * (noise(u, v, 16, 16, seed + 5) - 0.5), dv = 0.012 * (noise(u, v, 16, 16, seed + 6) - 0.5);
                const Near n = nearest(u + du, v + dv, across, down, seed, 0.85);
                if (n.border() < gap)
                    return joint * (0.8 + 0.25 * noise(u, v, 64, 64, seed + 7));
                const Shade stone = stones[static_cast<std::size_t>(random(n.x, n.y, seed + 8) * 0.999 * static_cast<double>(stones.size()))];
                return stone * ((0.84 + 0.2 * random(n.x, n.y, seed + 9) + 0.26 * (clouds(u, v, 16, seed + 10) - 0.5)) * (0.7 + 0.3 * step(gap, gap * 3.5, n.border())));
            };
        }
        /// Polished stone with veins.
        Painter marble(Shade ground, Shade vein, int cells, double sharp, int seed)
        {
            return [=](double u, double v) {
                const double bend = clouds(u, v, cells, seed), line = std::abs(noise(u + 0.3 * bend, v + 0.2 * bend, cells, cells, seed + 5) - 0.5) * 2;
                const double fine = std::abs(noise(u + 0.2 * bend, v, cells * 3, cells * 3, seed + 6) - 0.5) * 2;
                return mix(vein, ground, std::pow(line, sharp) * 0.75 + 0.25 * std::pow(fine, sharp)) * (0.95 + 0.1 * bend);
            };
        }
        Painter speckled(std::vector<Shade> grains, int cells, int seed)
        {
            return [=](double u, double v) {
                const Near a = nearest(u, v, cells, cells, seed), b = nearest(u, v, cells * 2, cells * 2, seed + 4);
                const auto pick = [&](const Near& n, int s) { return grains[static_cast<std::size_t>(random(n.x, n.y, s) * 0.999 * static_cast<double>(grains.size()))]; };
                return mix(pick(a, seed + 2), pick(b, seed + 3), 0.45) * (0.92 + 0.16 * noise(u, v, 128, 128, seed + 7));
            };
        }

        // ---- tiles ---------------------------------------------------------------------------------
        Painter tiles(std::vector<Shade> shades, Shade joint, int across, int down, double gap, double spread = 0.05, bool checked = false)
        {
            return [=](double u, double v) {
                const double x = u * across, y = v * down, fx = fract(x), fy = fract(y), narrow = gap * across / down;
                const int i = whole(x), k = whole(y);
                if (fx < narrow || fy < gap)
                    return joint * (0.95 + 0.1 * noise(u, v, 64, 64, 8));
                const std::size_t which = checked ? static_cast<std::size_t>(i + k) % shades.size() : static_cast<std::size_t>(random(i, k, 6) * 0.999 * static_cast<double>(shades.size()));
                const double shine = 0.03 * (1 - fy) + 0.02 * step(gap, gap * 3, std::min(fx, fy));
                return shades[which] * (1 - spread + spread * random(i, k, 7) + 0.03 * clouds(u, v, 12, 3) + shine);
            };
        }
        Painter hexagons(std::vector<Shade> shades, Shade joint, int across, int down, double gap)
        {
            return [=](double u, double v) {
                // Two grids of middles, one between the other.
                const double x = u * across, y = v * down;
                double best = 9, second = 9;
                int id = 0, row = 0;
                for (int k = whole(y * 2) - 2; k <= whole(y * 2) + 3; ++k)
                    for (int i = whole(x) - 1; i <= whole(x) + 2; ++i)
                    {
                        const double dx = (x - i - (k % 2 != 0 ? 0.5 : 0)) * 1.0, dy = (y - k * 0.5) * std::numbers::sqrt3;
                        const double d = std::hypot(dx, dy);
                        if (d < best)
                            second = best, best = d, id = wrapped(i, across), row = wrapped(k, down * 2);
                        else
                            second = std::min(second, d);
                    }
                if (second - best < gap)
                    return joint;
                return shades[static_cast<std::size_t>(random(id, row, 12) * 0.999 * static_cast<double>(shades.size()))] * (0.94 + 0.08 * random(id, row, 14));
            };
        }
        /// Pairs of bricks or boards at a right angle to each other.
        Painter basket(Shade one, Shade two, Shade joint, int cells, int strips, double gap)
        {
            return [=](double u, double v) {
                const double x = u * cells, y = v * cells;
                const bool turned = (whole(x) + whole(y)) % 2 != 0;
                const double across = turned ? fract(x) : fract(y), along = turned ? fract(y) : fract(x), s = across * strips;
                if (fract(s) < gap * strips * 0.5 || along < gap * 0.5)
                    return joint;
                const double grainy = turned ? noise(u, v, 128, 16, 41) : noise(u, v, 16, 128, 42);
                return (turned ? two : one) * (0.84 + 0.14 * random(whole(x) * strips + whole(s), whole(y), turned ? 43 : 44) + 0.12 * grainy);
            };
        }
        Painter herringbone(Shade one, Shade two, Shade joint, int cells, double gap)
        {
            // Strips of length 4 and width 1, stepping down: the pattern repeats after 8.
            return [=](double u, double v) {
                const double x = u * 8 * cells, y = v * 8 * cells;
                const int i = whole(x), k = whole(y), d = wrapped(i - k, 8);
                const bool level = d < 4;
                const double fx = fract(x), fy = fract(y);
                const double begin = level ? d + fx : wrapped(k - i - 1, 8) + fy, across = level ? fy : fx;
                const int id = level ? wrapped(i - d, 8 * cells) * 97 + wrapped(k, 8 * cells) : wrapped(k - wrapped(k - i - 1, 8), 8 * cells) * 89 + wrapped(i, 8 * cells) + 7;
                if (across < gap || begin < gap)
                    return joint;
                const double grainy = level ? noise(u, v, 24, 160, 45) : noise(u, v, 160, 24, 46);
                return (level ? one : two) * (0.82 + 0.16 * random(id, 3, 47) + 0.14 * grainy);
            };
        }

        // ---- wood ----------------------------------------------------------------------------------
        double fibres(double u, double v, int count, int plank)
        {
            const double bend = noise(u, v, 3, count, 21) * 3;
            const double rings = wave(fract(v * count) * 5 + bend + 4 * noise(u, v, 2, count * 2, 30 + plank));
            return 0.55 * rings + 0.45 * noise(u, v, 6, 160, 40);
        }
        Painter planks(Shade wood, int count, double contrast = 1, double gap = 0.05, bool upright = false, int cuts = 0)
        {
            return [=](double a, double b) {
                const double u = upright ? b : a, v = upright ? a : b;
                const int plank = whole(v * count);
                const double fy = fract(v * count), x = u * std::max(1, cuts) + random(plank, 2, 12);
                const int piece = cuts > 0 ? wrapped(whole(x), cuts) : 0;
                const bool joint = fy < gap || (cuts > 0 && fract(x) < 0.004 * cuts);
                return wood * ((joint ? 0.5 : 1.0) * (0.86 + 0.13 * random(plank, piece + 1, 11) + contrast * 0.2 * (fibres(u + 0.37 * piece, v, count, plank + 7 * piece) - 0.5)));
            };
        }
        Painter board(Shade light, Shade dark, int rings, int seed)
        {
            return [=](double u, double v) {
                const double bend = 0.35 * noise(u, v, 2, 3, seed) + 0.1 * noise(u, v, 4, 8, seed + 1);
                const double ring = wave(rings * (v + bend * 0.6)), fine = noise(u, v, 8, 192, seed + 2);
                return mix(dark, light, 0.25 + 0.5 * ring * ring + 0.35 * fine);
            };
        }
        Painter chips(std::vector<Shade> shades, int cells, int seed)
        {
            return [=](double u, double v) {
                Shade s{};
                for (int layer = 0; layer < 2; ++layer)
                {
                    const Near n = nearest(u, v, cells, cells, seed + layer * 10);
                    const double angle = random(n.x, n.y, seed + 3 + layer) * PI, along = n.dx * std::cos(angle) + n.dy * std::sin(angle);
                    const Shade chip = shades[static_cast<std::size_t>(random(n.x, n.y, seed + 4 + layer) * 0.999 * static_cast<double>(shades.size()))] * (0.85 + 0.1 * wave(along * 3) + 0.12 * (n.border() > 0.08 ? 1 : 0));
                    s = layer == 0 ? chip : mix(s, chip, n.distance < 0.42 ? 1 : 0);
                }
                return s;
            };
        }

        // ---- ground, plaster, plants ----------------------------------------------------------------
        Painter grain(Shade light, Shade dark, int cells, int seed, double fine = 0.35)
        {
            return [=](double u, double v) { return mix(dark, light, (1 - fine) * clouds(u, v, cells, seed) + fine * noise(u, v, 96, 96, seed + 9)); };
        }
        Painter cracked(Painter below, Shade crack, int cells, double width, int seed)
        {
            return [=](double u, double v) {
                const double bend = 0.05 * (clouds(u, v, 8, seed) - 0.5);
                const double border = nearest(u + bend, v - bend, cells, cells, seed + 3).border();
                return mix(crack, below(u, v), step(0, width, border));
            };
        }
        Painter grooved(Painter below, int across, int down, double width, double dark)
        {
            return [=](double u, double v) {
                const bool in = (across > 0 && fract(u * across) < width * across) || (down > 0 && fract(v * down) < width * down);
                return below(u, v) * (in ? dark : 1.0);
            };
        }
        Painter pebbles(std::vector<Shade> stones, Shade between, int cells, double gap, int seed)
        {
            return [=](double u, double v) {
                const Near n = nearest(u, v, cells, cells, seed, 0.8);
                if (n.border() < gap)
                    return between * (0.7 + 0.5 * n.border() / gap);
                const Shade s = stones[static_cast<std::size_t>(random(n.x, n.y, seed + 2) * 0.999 * static_cast<double>(stones.size()))];
                return s * (1.12 - 0.5 * n.distance - 0.12 * n.dy + 0.12 * (random(n.x, n.y, seed + 4) - 0.5));
            };
        }
        /// Leaves one over the other.
        Painter leaves(Shade light, Shade dark, int cells, double slender, int seed, Shade bloom = {}, double blooms = 0, bool gaps = false)
        {
            return [=](double u, double v) {
                Shade s = gaps ? Shade{dark.r * 0.5, dark.g * 0.5, dark.b * 0.5, 0} : dark * 0.55;
                for (int layer = 0; layer < 4; ++layer)
                {
                    const int n = cells + layer * 2, at = seed + layer * 20;
                    const double x = u * n, y = v * n;
                    for (int k = whole(y) - 1; k <= whole(y) + 1; ++k)
                        for (int i = whole(x) - 1; i <= whole(x) + 1; ++i)
                        {
                            const int wi = wrapped(i, n), wk = wrapped(k, n);
                            const double dx = x - i - random(wi, wk, at), dy = y - k - random(wi, wk, at + 1), turn = random(wi, wk, at + 2) * 2 * PI;
                            const double a = dx * std::cos(turn) + dy * std::sin(turn), b = -dx * std::sin(turn) + dy * std::cos(turn);
                            const double half = 0.62, across = std::abs(b) * slender / (half * (1 - (a / half) * (a / half)) + 1e-9);
                            if (std::abs(a) >= half || across >= 1)
                                continue;
                            const bool flower = random(wi, wk, at + 3) < blooms;
                            const double lit = 0.35 + 0.65 * random(wi, wk, at + 4) * (0.5 + 0.17 * layer);
                            s = (flower ? bloom : mix(dark, light, lit)) * ((std::abs(b) < 0.03 ? 0.85 : 1.0) * (0.85 + 0.15 * (1 - across)));
                            s.a = 255;
                        }
                }
                return s;
            };
        }
        /// Thin blades that stand upright.
        Painter blades(Shade light, Shade dark, int across, int down, int seed)
        {
            return [=](double u, double v) {
                const double lean = 0.03 * (noise(u, v, 8, 8, seed + 4) - 0.5);
                const double a = noise(u + lean, v, across, down, seed), b = noise(u - lean, v, across * 2, down, seed + 1), c = clouds(u, v, 5, seed + 2);
                return mix(dark, light, 0.2 + 0.9 * (0.4 * a + 0.35 * b + 0.35 * c - 0.1));
            };
        }

        // ---- metal ---------------------------------------------------------------------------------
        Painter brushed(Shade metal, int seed)
        {
            return [=](double u, double v) { return metal * (0.9 + 0.12 * noise(u, v, 4, 200, seed) + 0.07 * noise(u, v, 2, 60, seed + 1) + 0.03 * wave(v)); };
        }
        Painter treadplate(Shade metal, int cells)
        {
            return [=](double u, double v) {
                const double x = u * cells, y = v * cells;
                const double turn = (whole(x) + whole(y)) % 2 != 0 ? 1 : -1, dx = fract(x) - 0.5, dy = fract(y) - 0.5;
                const double a = (dx + turn * dy) / std::numbers::sqrt2, b = (dx - turn * dy) / std::numbers::sqrt2;
                const double bump = std::hypot(a / 0.4, b / 0.11);
                return metal * (bump < 1 ? 1.1 + 0.25 * -b / 0.11 : 0.88 + 0.06 * noise(u, v, 90, 90, 51) - (bump < 1.35 && b > 0 ? 0.16 : 0));
            };
        }
        Painter corrugated(Shade metal, int waves, int sheets, double rust = 0, bool level = false)
        {
            return [=](double a, double b) {
                const double u = level ? b : a, v = level ? a : b;
                const double seam = fract(v * sheets) < 0.012 ? 0.6 : 1;
                const Shade s = metal * (seam * (0.62 + 0.5 * wave(u * waves) + 0.05 * noise(u, v, 40, 8, 52)));
                return rust > 0 ? mix(s, Shade{142, 74, 38} * (0.7 + 0.5 * noise(u, v, 60, 60, 54)), rust * step(0.4, 0.75, clouds(u, v, 5, 53) + 0.12 * wave(u * waves))) : s;
            };
        }
        Painter panels(Shade metal, int across, int down, bool rivets)
        {
            return [=](double u, double v) {
                const double x = fract(u * across), y = fract(v * down);
                if (std::min(x, 1 - x) < 0.008 * across || std::min(y, 1 - y) < 0.008 * down)
                    return metal * 0.5;
                double light = 0.94 + 0.05 * random(whole(u * across), whole(v * down), 55) + 0.05 * clouds(u, v, 6, 56) + 0.05 * (1 - y);
                if (rivets)
                {
                    const double inset = 0.09, rx = std::min(x, 1 - x) < inset * 1.6 ? std::min(x, 1 - x) - inset : 9, ry = off(y * 4) / 8;
                    if (const double d = std::hypot(rx, ry); d < 0.022)
                        light += 0.18 - d * 6;
                }
                return metal * light;
            };
        }
        /// Round or square holes in a sheet.
        Painter punched(Shade metal, int cells, double hole, bool shifted)
        {
            return [=](double u, double v) {
                const int row = whole(v * cells);
                const double x = fract(u * cells + (shifted && row % 2 != 0 ? 0.5 : 0)) - 0.5, y = fract(v * cells) - 0.5, d = shifted ? std::hypot(x, y) : std::max(std::abs(x), std::abs(y));
                Shade s = metal * (0.95 + 0.07 * noise(u, v, 60, 60, 57) - (d < hole + 0.07 ? 0.2 * (0.5 - y) : 0));
                s.a = 255 * step(hole - 0.03, hole + 0.03, d);
                return s;
            };
        }

        // ---- roofs ---------------------------------------------------------------------------------
        Painter roofTiles(Shade tile, int across, int down, double spread = 0.15)
        {
            return [=](double u, double v) {
                const int row = whole(v * down);
                const double x = u * across + (row % 2 != 0 ? 0.5 : 0), curve = off(x), low = fract(v * down);
                return tile * ((0.6 + 0.4 * std::sqrt(std::max(0.0, 1 - curve * curve))) * (low > 0.88 ? 0.58 : 0.88 + 0.12 * low) * (1 - spread + 1.4 * spread * random(wrapped(whole(x), across), row, 4) + 0.1 * (noise(u, v, 50, 50, 61) - 0.5)));
            };
        }
        Painter beaver(Shade tile, int across, int down, bool round)
        {
            return [=](double u, double v) {
                const int row = whole(v * down);
                double low = fract(v * down);
                int r = row;
                double x = u * across + (row % 2 != 0 ? 0.5 : 0);
                // Below its tip one sees the tile of the next row.
                const auto tipOf = [&](double a) { return round ? 1 - 0.55 * (1 - std::sqrt(std::max(0.0, 1 - off(a) * off(a)))) : 1.0; };
                const double before = u * across + (row % 2 != 0 ? 0 : 0.5);
                double shadow = 1;
                if (const double hang = tipOf(before) - 1 + 0.45; low < hang && round)
                    x = before, r = row - 1, low = 0.55 + low;
                else
                    shadow = step(0, 0.16, low - std::max(0.0, round ? hang : 0));
                const double side = off(x) > 0.96 ? 0.6 : 1;
                return tile * (side * (0.62 + 0.38 * shadow) * (0.82 + 0.24 * random(wrapped(whole(x), across), wrapped(r, down), 62) + 0.14 * (noise(u, v, 40, 40, 63) - 0.5)));
            };
        }
        Painter shingles(Shade one, Shade two, int rows, int perRow)
        {
            return [=](double u, double v) {
                const int row = whole(v * rows);
                const double x = u * perRow + random(row, 0, 64) * 3, low = fract(v * rows), jag = 0.86 + 0.14 * random(wrapped(whole(x), perRow), row, 65);
                if (fract(x) < 0.05)
                    return one * 0.45;
                return mix(one, two, random(wrapped(whole(x), perRow), row, 66)) * ((low > jag ? 0.55 : 0.8 + 0.2 * low) * (0.85 + 0.3 * noise(u, v, 140, 20, 67)));
            };
        }
        Painter seams(Shade metal, int count)
        {
            return [=](double u, double v) {
                const double x = fract(u * count);
                return metal * ((x < 0.05 ? 1.22 : x < 0.12 ? 0.66 : 0.96 + 0.05 * wave(x)) * (0.97 + 0.05 * noise(u, v, 6, 6, 68)));
            };
        }
        Painter thatch(Shade light, Shade dark)
        {
            return [=](double u, double v) { return mix(dark, light, 0.75 * noise(u, v, 110, 14, 69) + 0.35 * noise(u, v, 60, 40, 70)) * (0.7 + 0.3 * step(0, 0.35, fract(v * 4 + 0.12 * noise(u, v, 20, 4, 71)))); };
        }

        // ---- cloth, blinds, fences -------------------------------------------------------------------
        Painter woven(Shade warp, Shade weft, int threads)
        {
            return [=](double u, double v) {
                const double x = u * threads, y = v * threads;
                const bool over = (whole(x) + whole(y)) % 2 == 0;
                const double round = over ? 1 - 0.45 * off(x) * off(x) : 1 - 0.45 * off(y) * off(y);
                return (over ? warp : weft) * (round * (0.92 + 0.14 * noise(u, v, 64, 64, 72)));
            };
        }
        Painter stripes(std::vector<std::pair<Shade, double>> bands, bool level, Painter over = {})
        {
            double sum = 0;
            for (auto& [shade, width] : bands)
                sum += width, width = sum;
            return [=](double u, double v) {
                const double x = (level ? v : u) * sum;
                Shade s = bands.back().first;
                for (const auto& [shade, to] : bands)
                    if (x < to)
                    {
                        s = shade;
                        break;
                    }
                return s * (over ? over(u, v).r / 255 : 0.95 + 0.08 * noise(u, v, 90, 90, 73));
            };
        }
        Painter plaid(Shade ground, Shade one, Shade two)
        {
            return [=](double u, double v) {
                const auto band = [](double x) { return x < 0.36 ? 1 : x > 0.6 && x < 0.66 ? 2 : 0; };
                Shade s = ground;
                for (const double x : {fract(u * 2), fract(v * 2)})
                    if (const int b = band(x); b != 0)
                        s = mix(s, b == 1 ? one : two, 0.5);
                return s * (0.88 + 0.12 * wave((u + v) * 64) + 0.04 * noise(u, v, 80, 80, 74));
            };
        }
        Painter carpet(Shade light, Shade dark, int seed)
        {
            return [=](double u, double v) {
                const Near n = nearest(u, v, 52, 52, seed);
                return mix(dark, light, 0.9 - n.distance * 0.8 + 0.3 * (random(n.x, n.y, seed + 2) - 0.5) + 0.25 * (clouds(u, v, 4, seed + 3) - 0.5));
            };
        }
        Painter dotted(Shade ground, Shade dot, int cells, double radius)
        {
            return [=](double u, double v) {
                const int row = whole(v * cells);
                const double x = fract(u * cells + (row % 2) * 0.5) - 0.5, y = fract(v * cells) - 0.5;
                return mix(dot, ground, step(radius - 0.04, radius + 0.04, std::hypot(x, y))) * (0.95 + 0.07 * noise(u, v, 90, 90, 75));
            };
        }
        Painter slats(Shade slat, int count, double open, bool upright, double cords = 0)
        {
            return [=](double a, double b) {
                const double u = upright ? b : a, v = upright ? a : b, y = fract(v * count);
                if (cords > 0 && off(u * cords) > 0.965)
                    return Shade{235, 232, 224, 255};
                if (y < open)
                    return Shade{slat.r, slat.g, slat.b, 0};
                const double t = (y - open) / (1 - open);
                return slat * (1.06 - 0.34 * t * t + 0.05 * (noise(u, v, 6, count, 76) - 0.5));
            };
        }
        /// Upright boards or bars with rails behind them.
        Painter fence(Shade wood, int boards, double open, std::vector<double> rails, double railWidth, double top, bool pointed, bool grainy = true)
        {
            return [=](double u, double v) {
                const double x = fract(u * boards), t = (x - open / 2) / (1 - open);
                const int id = whole(u * boards);
                const double tip = pointed ? top + 0.6 * std::abs(t - 0.5) * (1 - open) / boards : top;
                const auto shade = [&](double light) { return wood * (light * (grainy ? 0.86 + 0.12 * random(id, 1, 81) + 0.14 * noise(u, v, 128, 6, 82) : 1.0)); };
                if (t > 0 && t < 1 && v > tip)
                    return shade(0.86 + 0.2 * std::sin(PI * t));
                for (const double rail : rails)
                    if (std::abs(v - rail) < railWidth / 2)
                        return shade(0.72);
                return Shade{wood.r, wood.g, wood.b, 0};
            };
        }
        Painter chainLink(Shade wire, int cells, double width)
        {
            return [=](double u, double v) {
                const double a = fract((u + v) * cells), b = fract((u - v) * cells + 0.02 * std::sin(2 * PI * (u + v) * cells));
                const double d = std::min({a, 1 - a, b, 1 - b});
                Shade s = wire * (1.15 - 0.5 * d / width);
                s.a = 255 * (1 - step(width * 0.7, width * 1.2, d));
                return s;
            };
        }
        Painter lattice(Shade wood, int cells, double width, bool slanted)
        {
            return [=](double u, double v) {
                const double a = fract(slanted ? (u + v) * cells : u * cells), b = fract(slanted ? (u - v) * cells : v * cells);
                const bool first = a < width, second = b < width;
                if (!first && !second)
                    return Shade{wood.r, wood.g, wood.b, 0};
                const double t = first ? a / width : b / width;
                return wood * ((first ? 1.0 : 0.82) * (0.88 + 0.18 * std::sin(PI * t)) * (0.94 + 0.1 * noise(u, v, 80, 80, 83)));
            };
        }

        // ---- water, glass, hatching ------------------------------------------------------------------
        Painter water(Shade light, Shade deep, int cells, double sharp, int seed)
        {
            return [=](double u, double v) {
                const double bend = 0.12 * noise(u, v, cells, cells, seed), a = std::abs(noise(u + bend, v, cells, cells * 2, seed + 1) - noise(u, v + bend, cells * 2, cells * 3, seed + 2));
                return mix(light, deep, std::pow(std::min(1.0, a * 2.4), sharp));
            };
        }
        /// The bright net on the ground of a pool.
        Painter pool(Shade ground, Shade light, int cells, int tilesAcross)
        {
            return [=](double u, double v) {
                const double bu = 0.03 * (noise(u, v, 6, 6, 91) - 0.5), bv = 0.03 * (noise(u, v, 6, 6, 92) - 0.5);
                const double net = 1 - step(0, 0.3, nearest(u + bu, v + bv, cells, cells, 93).border());
                const bool joint = tilesAcross > 0 && (fract((u + bu * 0.6) * tilesAcross) < 0.05 || fract((v + bv * 0.6) * tilesAcross) < 0.05);
                return mix(ground * (joint ? 1.12 : 1.0), light, 0.65 * net + 0.1 * clouds(u, v, 4, 94));
            };
        }
        /// Lines of ink on paper, slightly shaken.
        Painter hatched(int lines, bool crossed, bool upright, double weight, Shade paper = {255, 255, 252}, Shade ink = {50, 50, 56})
        {
            return [=](double u, double v) {
                const double shake = 0.012 * (noise(u, v, 8, 8, 95) - 0.5) + 0.004 * (noise(u, v, 40, 40, 96) - 0.5);
                const auto stroke = [&](double x, int salt) { return step(weight * (0.5 + 0.8 * noise(u, v, 12, 12, 97 + salt)), 0.0, off(x + 0.5) * 0.5); };
                double dark = stroke((upright ? u + shake : u + v + shake) * lines, 0);
                if (crossed)
                    dark = std::max(dark, stroke((upright ? v - shake : u - v - shake) * lines, 1));
                return mix(paper, ink, dark);
            };
        }
        Painter stippled(int cells, double least, double most, Shade paper, Shade ink)
        {
            return [=](double u, double v) {
                const Near n = nearest(u, v, cells, cells, 101);
                return mix(ink, paper, step(-0.05, 0.05, n.distance - std::lerp(least, most, random(n.x, n.y, 103))));
            };
        }
        Painter paper(Shade shade, double rough)
        {
            return [=](double u, double v) { return shade * (1 - rough + rough * (0.6 * noise(u, v, 128, 128, 104) + 0.4 * clouds(u, v, 10, 105))); };
        }
        Painter wash(Shade shade, int seed)
        {
            return [=](double u, double v) {
                const double wet = clouds(u, v, 3, seed), rim = std::abs(noise(u, v, 4, 4, seed + 5) - 0.5) * 2;
                return mix(Shade{255, 254, 250}, shade, 0.55 + 0.5 * wet - 0.25 * step(0, 0.2, rim)) * (0.96 + 0.05 * noise(u, v, 128, 128, seed + 6));
            };
        }
        Painter frosted(Shade glass, int cells)
        {
            return [=](double u, double v) {
                const Near n = nearest(u, v, cells, cells, 111);
                return glass * (0.88 + 0.2 * n.distance + 0.1 * (n.dx - n.dy));
            };
        }
        Painter reeded(Shade glass, int count)
        {
            return [=](double u, double) { return glass * (0.8 + 0.28 * std::sqrt(1 - off(u * count) * off(u * count) * 0.96)); };
        }
        Painter glassBlocks(Shade glass, int cells)
        {
            return [=](double u, double v) {
                const double x = fract(u * cells), y = fract(v * cells), border = std::min({x, y, 1 - x, 1 - y});
                if (border < 0.045)
                    return Shade{226, 226, 222, 255};
                return glass * (0.84 + 0.2 * step(0.045, 0.16, border) + 0.1 * noise(u, v, 12 * cells, 3 * cells, 112) + (border < 0.1 && y < 0.3 ? 0.12 : 0));
            };
        }
    }

    const std::vector<Recipe>& recipes()
    {
        static const std::vector<Recipe> all = [] {
            const char *masonry = "Brick and Siding", *concrete = "Concrete and Asphalt", *stone = "Stone", *tile = "Tiles", *wood = "Wood", *roof = "Roofs", *metal = "Metal", *ground = "Ground", *plants = "Plants", *cloth = "Carpet and Fabric",
                       *blinds = "Blinds and Screens", *fences = "Fences", *aqua = "Water", *glass = "Glass", *hatch = "Paper and Hatching";
            const Shade mortar{196, 190, 180}, grout{178, 178, 176}, pine{226, 186, 126}, oak{178, 128, 78}, walnut{108, 72, 48}, steel{176, 182, 188};
            return std::vector<Recipe>{
                {masonry, "Red Brick", 1000, 1000, bricks({176, 84, 62}, mortar, 12, 4)},
                {masonry, "Yellow Brick", 1000, 1000, bricks({206, 172, 112}, {214, 208, 196}, 12, 4)},
                {masonry, "Dark Brick", 1000, 1000, bricks({108, 68, 60}, {120, 114, 108}, 12, 4, Bond::Running, 0.35)},
                {masonry, "White Brick", 1000, 1000, bricks({232, 228, 220}, {206, 202, 194}, 12, 4, Bond::Running, 0.08)},
                {masonry, "Old Brick", 1000, 1000, bricks({168, 92, 68}, {168, 160, 146}, 12, 4, Bond::Running, 0.35, 0.1, {118, 84, 74}, 0.3)},
                {masonry, "Stacked Brick", 1000, 1000, bricks({186, 104, 76}, mortar, 12, 4, Bond::Stack, 0.18)},
                {masonry, "Long Brick", 1200, 1200, bricks({150, 118, 100}, {104, 98, 92}, 24, 3, Bond::Third, 0.3, 0.12, {96, 88, 88}, 0.35)},
                {masonry, "Concrete Block", 1200, 1200, bricks({176, 174, 168}, {150, 148, 142}, 6, 3, Bond::Running, 0.12, 0.05)},
                {masonry, "White Siding", 1200, 1200, planks({238, 238, 232}, 8, 0.12, 0.07)},
                {masonry, "Blue Siding", 1200, 1200, planks({134, 158, 176}, 8, 0.12, 0.07)},
                {masonry, "Board and Batten", 1200, 1200, planks({150, 60, 50}, 6, 0.4, 0.09, true)},
                {masonry, "Plaster", 2000, 2000, grain({240, 234, 220}, {216, 208, 192}, 8, 120, 0.6)},

                {concrete, "Concrete", 2000, 2000, grain({196, 194, 190}, {150, 149, 146}, 6, 50)},
                {concrete, "Light Concrete", 2000, 2000, grain({222, 220, 216}, {190, 188, 184}, 5, 130)},
                {concrete, "Dark Concrete", 2000, 2000, grain({128, 128, 126}, {90, 90, 90}, 6, 131)},
                {concrete, "Cast Concrete Panels", 2400, 2400, grooved(grain({196, 195, 192}, {164, 163, 160}, 5, 132), 2, 2, 0.006, 0.6)},
                {concrete, "Board Formed Concrete", 1600, 1600, planks({178, 176, 170}, 10, 0.6, 0.05)},
                {concrete, "Cracked Concrete", 2400, 2400, cracked(grain({184, 180, 172}, {146, 143, 138}, 6, 133), {92, 88, 82}, 4, 0.035, 134)},
                {concrete, "Exposed Aggregate", 800, 800, pebbles({{186, 172, 150}, {150, 140, 128}, {206, 198, 184}, {122, 112, 104}}, {164, 158, 148}, 30, 0.14, 135)},
                {concrete, "New Asphalt", 1500, 1500, speckled({{48, 48, 50}, {60, 60, 62}, {40, 40, 42}, {84, 84, 84}}, 60, 136)},
                {concrete, "Old Asphalt", 2000, 2000, cracked(speckled({{112, 110, 106}, {128, 126, 122}, {96, 94, 92}, {146, 144, 138}}, 60, 137), {62, 60, 58}, 5, 0.03, 138)},
                {concrete, "Terrazzo", 1000, 1000, pebbles({{200, 180, 160}, {140, 130, 126}, {232, 228, 220}, {168, 110, 90}}, {226, 222, 212}, 26, 0.34, 139)},

                {stone, "Sandstone", 1500, 1500, grain({222, 196, 150}, {186, 152, 104}, 5, 60)},
                {stone, "Limestone Blocks", 2000, 2000, ashlar({{218, 208, 184}, {206, 194, 168}, {226, 218, 198}}, {168, 158, 138}, {3, 2, 3, 2.4}, 4, 0.006)},
                {stone, "Granite Blocks", 2000, 2000, ashlar({{150, 148, 148}, {134, 134, 138}, {168, 164, 160}}, {104, 102, 100}, {2, 3, 2, 3, 2}, 5, 0.008)},
                {stone, "Dry Stone Wall", 1500, 1500, ashlar({{138, 130, 114}, {118, 112, 102}, {158, 148, 128}, {104, 100, 94}}, {50, 48, 42}, {2, 1.2, 1.7, 1, 2.2, 1.3, 1.8, 1.1, 1.6}, 6, 0.006)},
                {stone, "Field Stone", 1800, 1800, fieldstone({{160, 150, 132}, {134, 128, 120}, {178, 164, 138}, {118, 110, 100}}, {188, 182, 168}, 7, 9, 0.07, 140)},
                {stone, "Flagstone", 2400, 2400, fieldstone({{164, 146, 126}, {150, 140, 132}, {176, 158, 134}, {140, 126, 116}}, {110, 104, 92}, 5, 5, 0.05, 150)},
                {stone, "White Marble", 1200, 1200, marble({240, 238, 234}, {158, 160, 166}, 3, 0.35, 160)},
                {stone, "Black Marble", 1200, 1200, marble({34, 34, 38}, {176, 172, 164}, 3, 0.22, 165)},
                {stone, "Green Marble", 1200, 1200, marble({54, 92, 76}, {164, 190, 172}, 4, 0.3, 170)},
                {stone, "Gray Granite", 800, 800, speckled({{150, 148, 146}, {188, 186, 184}, {92, 90, 92}, {214, 212, 208}}, 48, 175)},
                {stone, "Red Granite", 800, 800, speckled({{168, 104, 92}, {188, 130, 114}, {86, 66, 64}, {206, 170, 154}}, 48, 180)},
                {stone, "Slate", 1200, 1200, grain({104, 114, 124}, {64, 72, 82}, 5, 185, 0.2)},

                {tile, "White Tiles", 1000, 1000, tiles({{244, 244, 240}}, grout, 5, 5, 0.03)},
                {tile, "Blue Tiles", 1000, 1000, tiles({{86, 132, 176}}, {222, 226, 230}, 5, 5, 0.03, 0.1)},
                {tile, "Checkered Tiles", 1200, 1200, tiles({{236, 234, 228}, {44, 44, 48}}, {150, 150, 148}, 4, 4, 0.015, 0.05, true)},
                {tile, "Terracotta Tiles", 1200, 1200, tiles({{190, 108, 74}, {200, 122, 84}, {178, 98, 68}}, {202, 190, 172}, 4, 4, 0.035, 0.14)},
                {tile, "Metro Tiles", 1000, 1000, bricks({238, 240, 238}, {186, 188, 188}, 10, 5, Bond::Running, 0.05, 0.05)},
                {tile, "Glass Mosaic", 500, 500, tiles({{70, 140, 170}, {96, 168, 188}, {52, 112, 150}, {140, 196, 204}, {40, 90, 128}}, {226, 230, 228}, 16, 16, 0.09, 0.12)},
                {tile, "Earth Mosaic", 500, 500, tiles({{182, 142, 100}, {146, 104, 76}, {206, 178, 136}, {112, 84, 66}, {190, 160, 128}}, {214, 206, 190}, 16, 16, 0.09, 0.12)},
                {tile, "Hexagon Tiles", 600, 520, hexagons({{240, 240, 236}, {228, 228, 224}}, {120, 122, 124}, 6, 3, 0.09)},
                {tile, "Colored Hexagons", 900, 780, hexagons({{206, 142, 96}, {228, 206, 168}, {104, 132, 128}, {170, 88, 66}}, {236, 230, 218}, 6, 3, 0.07)},
                {tile, "Stone Tiles", 1600, 1600, tiles({{176, 168, 154}, {160, 154, 144}, {188, 180, 166}}, {126, 122, 114}, 4, 4, 0.02, 0.1)},
                {tile, "Slate Tiles", 1600, 1600, tiles({{84, 94, 102}, {98, 106, 112}, {74, 82, 92}}, {48, 52, 56}, 4, 4, 0.02, 0.14)},
                {tile, "Paving", 2000, 2000, tiles({{168, 164, 156}}, {112, 110, 104}, 4, 4, 0.02, 0.1)},

                {wood, "Pine Boards", 1200, 1200, planks(pine, 8)},
                {wood, "Oak Boards", 1200, 1200, planks(oak, 8)},
                {wood, "Dark Boards", 1200, 1200, planks(walnut, 8)},
                {wood, "Oak Floor", 1600, 1600, planks({196, 150, 98}, 12, 0.8, 0.05, false, 2)},
                {wood, "Cherry Floor", 1600, 1600, planks({160, 84, 54}, 12, 0.8, 0.05, false, 2)},
                {wood, "Gray Decking", 1400, 1400, planks({158, 152, 144}, 10, 1, 0.07)},
                {wood, "Herringbone Parquet", 1200, 1200, herringbone({190, 142, 92}, {172, 124, 78}, {104, 72, 46}, 1, 0.03)},
                {wood, "Basket Parquet", 1000, 1000, basket({200, 154, 102}, {180, 132, 84}, {112, 78, 50}, 4, 5, 0.025)},
                {wood, "Beech", 1000, 1000, board({228, 194, 150}, {204, 164, 118}, 5, 190)},
                {wood, "Walnut", 1000, 1000, board({128, 88, 60}, {76, 48, 34}, 6, 195)},
                {wood, "Mahogany", 1000, 1000, board({148, 74, 48}, {96, 40, 28}, 6, 200)},
                {wood, "Plywood", 1200, 1200, board({224, 194, 146}, {202, 164, 112}, 3, 205)},
                {wood, "Chipboard", 1000, 1000, chips({{206, 168, 112}, {188, 146, 92}, {220, 188, 136}, {168, 126, 78}}, 16, 210)},

                {roof, "Clay Roof", 1600, 1800, roofTiles({196, 98, 66}, 8, 6)},
                {roof, "Old Clay Roof", 1600, 1800, roofTiles({158, 88, 66}, 8, 6, 0.35)},
                {roof, "Slate Roof", 1600, 1800, beaver({112, 122, 134}, 8, 8, false)},
                {roof, "Beaver Tail Tiles", 1600, 1600, beaver({186, 88, 60}, 9, 8, true)},
                {roof, "Green Glazed Tiles", 1600, 1800, roofTiles({64, 122, 92}, 8, 6, 0.08)},
                {roof, "Asphalt Shingles", 1800, 1800, shingles({84, 84, 88}, {112, 110, 110}, 12, 8)},
                {roof, "Brown Shingles", 1800, 1800, shingles({96, 74, 58}, {134, 106, 84}, 12, 8)},
                {roof, "Wood Shakes", 1800, 1800, shingles({140, 112, 84}, {178, 148, 114}, 8, 11)},
                {roof, "Standing Seam Copper", 2400, 2400, seams({112, 162, 144}, 4)},
                {roof, "Standing Seam Zinc", 2400, 2400, seams({146, 152, 158}, 4)},
                {roof, "Thatch", 2000, 2000, thatch({206, 178, 118}, {122, 96, 58})},
                {roof, "Roofing Gravel", 1500, 1500, pebbles({{178, 174, 166}, {150, 146, 140}, {200, 196, 188}}, {92, 90, 86}, 34, 0.1, 215)},

                {metal, "Brushed Steel", 1000, 1000, brushed({186, 190, 194}, 220)},
                {metal, "Brushed Aluminium", 1000, 1000, brushed({210, 212, 214}, 225)},
                {metal, "Gold", 1000, 1000, brushed({212, 170, 80}, 230)},
                {metal, "Copper", 1000, 1000, brushed({196, 118, 80}, 235)},
                {metal, "Tread Plate", 600, 600, treadplate({168, 172, 176}, 10)},
                {metal, "Corrugated Steel", 1200, 1200, corrugated({182, 188, 194}, 12, 1)},
                {metal, "Rusty Corrugated Steel", 1600, 1600, corrugated({168, 166, 162}, 14, 1, 0.9)},
                {metal, "Rust", 1500, 1500, grain({178, 98, 52}, {92, 48, 30}, 7, 240, 0.4)},
                {metal, "Riveted Panels", 2000, 2000, panels({152, 160, 168}, 2, 2, true)},
                {metal, "Facade Panels", 3000, 3000, panels({120, 128, 138}, 3, 6, false)},
                {metal, "Perforated Sheet", 400, 400, punched(steel, 14, 0.28, true)},
                {metal, "Wire Grating", 600, 600, punched({140, 146, 152}, 12, 0.36, false)},

                {ground, "Grass", 3000, 3000, grain({132, 168, 82}, {64, 104, 42}, 10, 70)},
                {ground, "Dry Grass", 3000, 3000, grain({196, 184, 112}, {132, 116, 62}, 10, 245)},
                {ground, "Gravel", 1500, 1500, pebbles({{186, 180, 170}, {150, 146, 140}, {206, 200, 190}, {126, 120, 114}}, {88, 84, 78}, 36, 0.12, 250)},
                {ground, "River Pebbles", 1200, 1200, pebbles({{168, 160, 150}, {120, 118, 120}, {200, 190, 174}, {150, 122, 104}, {98, 100, 104}}, {66, 62, 58}, 14, 0.1, 255)},
                {ground, "Sand", 2000, 2000, grain({232, 212, 166}, {206, 180, 130}, 6, 260, 0.5)},
                {ground, "Rippled Sand", 2500, 2500, [](double u, double v) { return mix({198, 170, 122}, {238, 218, 174}, wave(v * 12 + 1.4 * noise(u, v, 4, 4, 265)) * 0.8 + 0.2 * noise(u, v, 100, 100, 266)); }},
                {ground, "Soil", 3000, 3000, grain({142, 112, 82}, {88, 64, 44}, 8, 90)},
                {ground, "Dry Cracked Soil", 2400, 2400, cracked(grain({196, 172, 136}, {164, 138, 104}, 6, 270), {86, 66, 46}, 8, 0.1, 271)},
                {ground, "Bark Mulch", 1500, 1500, chips({{118, 76, 48}, {92, 58, 38}, {146, 100, 64}, {74, 46, 32}}, 22, 275)},
                {ground, "Snow", 3000, 3000, grain({252, 254, 255}, {222, 230, 240}, 5, 280, 0.2)},
                {ground, "Cobblestones", 1500, 1500, pebbles({{146, 142, 138}, {124, 122, 122}, {166, 160, 152}}, {70, 68, 62}, 12, 0.12, 285)},

                {plants, "Lawn", 1500, 1500, blades({134, 178, 74}, {44, 92, 32}, 90, 22, 290)},
                {plants, "Tall Grass", 1500, 1500, blades({168, 188, 96}, {58, 88, 34}, 60, 6, 295)},
                {plants, "Hedge", 1200, 1200, leaves({104, 150, 66}, {38, 74, 30}, 26, 1.7, 300)},
                {plants, "Ivy", 1200, 1200, leaves({92, 142, 78}, {30, 66, 38}, 12, 1.3, 305)},
                {plants, "Clover", 800, 800, leaves({116, 168, 86}, {46, 96, 44}, 14, 1.15, 310, {238, 226, 232}, 0.05)},
                {plants, "Flower Bed", 1200, 1200, leaves({110, 150, 70}, {42, 80, 34}, 14, 1.2, 315, {216, 72, 110}, 0.3)},
                {plants, "Spring Meadow", 1800, 1800, leaves({146, 178, 80}, {70, 112, 44}, 22, 2.4, 320, {246, 214, 74}, 0.12)},
                {plants, "Autumn Leaves", 1500, 1500, leaves({226, 156, 60}, {150, 74, 34}, 14, 1.4, 325, {188, 60, 40}, 0.3)},
                {plants, "Moss", 1000, 1000, carpet({136, 160, 70}, {62, 88, 34}, 330)},
                {plants, "Loose Foliage", 1500, 1500, leaves({112, 158, 72}, {44, 86, 36}, 8, 1.5, 335, {}, 0, true)},

                {cloth, "White Linen", 400, 400, woven({240, 236, 226}, {224, 218, 204}, 48)},
                {cloth, "Beige Canvas", 400, 400, woven({214, 196, 164}, {196, 176, 142}, 40)},
                {cloth, "Denim", 300, 300, woven({64, 90, 134}, {112, 134, 170}, 56)},
                {cloth, "Green Plaid", 600, 600, plaid({226, 224, 206}, {44, 96, 68}, {168, 44, 44})},
                {cloth, "Red Plaid", 600, 600, plaid({206, 52, 48}, {40, 40, 48}, {236, 226, 206})},
                {cloth, "Striped Awning", 800, 800, stripes({{{242, 240, 232}, 1}, {{38, 106, 128}, 1}, {{242, 240, 232}, 1}, {{38, 106, 128}, 1}}, false)},
                {cloth, "Dotted Cotton", 400, 400, dotted({64, 112, 150}, {244, 240, 230}, 8, 0.2)},
                {cloth, "Gray Carpet", 1000, 1000, carpet({168, 168, 166}, {112, 112, 114}, 340)},
                {cloth, "Beige Carpet", 1000, 1000, carpet({216, 198, 168}, {164, 144, 114}, 345)},
                {cloth, "Blue Carpet", 1000, 1000, carpet({92, 122, 164}, {44, 66, 104}, 350)},
                {cloth, "Red Carpet", 1000, 1000, carpet({176, 52, 56}, {104, 22, 32}, 355)},
                {cloth, "Leather", 600, 600, cracked(grain({142, 86, 56}, {118, 68, 44}, 6, 360), {84, 46, 30}, 34, 0.16, 361)},

                {blinds, "White Blinds", 1000, 1000, slats({240, 240, 236}, 20, 0.3, false, 2)},
                {blinds, "Wooden Blinds", 1000, 1000, slats({176, 124, 76}, 16, 0.25, false, 2)},
                {blinds, "Closed Blinds", 1000, 1000, slats({232, 230, 222}, 20, 0.0, false, 2)},
                {blinds, "Vertical Blinds", 1000, 1000, slats({226, 220, 206}, 10, 0.12, true)},
                {blinds, "Bamboo Blind", 1000, 1000, slats({200, 170, 108}, 48, 0.22, false, 4)},
                {blinds, "Shutter", 1000, 1000, slats({92, 122, 108}, 14, 0.0, false)},
                {blinds, "Insect Screen", 100, 100, lattice({84, 88, 92}, 14, 0.28, false)},
                {blinds, "Lattice Screen", 1000, 1000, lattice({234, 230, 220}, 6, 0.3, true)},
                {blinds, "Rattan", 600, 600, woven({204, 160, 102}, {176, 130, 78}, 18)},
                {blinds, "Paper Screen", 900, 900, [](double u, double v) { return fract(u * 2) < 0.03 || fract(v * 3) < 0.045 ? Shade{104, 72, 48, 255} : Shade{246, 242, 228, 225} * (0.96 + 0.05 * noise(u, v, 60, 60, 365)); }},

                {fences, "White Picket Fence", 1200, 1200, fence({240, 240, 236}, 8, 0.35, {0.35, 0.8}, 0.07, 0.1, true, false)},
                {fences, "Wooden Picket Fence", 1200, 1200, fence({186, 142, 92}, 8, 0.3, {0.35, 0.8}, 0.07, 0.1, true)},
                {fences, "Board Fence", 1800, 1800, fence({160, 116, 74}, 12, 0.03, {}, 0, 0.0, false)},
                {fences, "Gapped Board Fence", 1800, 1800, fence({168, 128, 86}, 12, 0.22, {0.2, 0.8}, 0.06, 0.03, false)},
                {fences, "Chain Link", 400, 400, chainLink({170, 176, 180}, 5, 0.06)},
                {fences, "Green Chain Link", 400, 400, chainLink({54, 108, 74}, 5, 0.06)},
                {fences, "Iron Railing", 1200, 1200, fence({40, 42, 46}, 9, 0.82, {0.12, 0.88}, 0.035, 0.03, false, false)},
                {fences, "Welded Mesh", 600, 600, lattice({110, 118, 116}, 6, 0.08, false)},
                {fences, "Garden Trellis", 1200, 1200, lattice({156, 112, 70}, 6, 0.2, true)},
                {fences, "Ranch Fence", 2400, 1200, [](double u, double v) {
                     const bool post = fract(u + 0.03) < 0.06;
                     const bool rail = v > 0.08 && fract((v - 0.08) * 3.3) < 0.5 && v < 0.85;
                     Shade s = Shade{236, 234, 228} * ((post ? 1.0 : 0.9) * (0.92 + 0.1 * noise(u, v, 8, 80, 370)));
                     s.a = post || rail ? 255 : 0;
                     return s;
                 }},

                {aqua, "Calm Water", 3000, 3000, water({150, 190, 206}, {76, 132, 164}, 5, 0.6, 375), 200},
                {aqua, "Rippled Water", 2000, 2000, water({186, 216, 224}, {64, 120, 150}, 8, 0.8, 380), 200},
                {aqua, "Deep Water", 4000, 4000, water({72, 120, 150}, {20, 52, 84}, 5, 0.5, 385), 230},
                {aqua, "Swimming Pool", 2000, 2000, pool({86, 184, 210}, {222, 248, 252}, 7, 10), 215},
                {aqua, "Lagoon", 3000, 3000, pool({96, 200, 190}, {226, 250, 240}, 6, 0), 190},
                {aqua, "Green Pond", 3000, 3000, water({134, 160, 110}, {52, 82, 58}, 5, 0.7, 390), 225},
                {aqua, "Ice", 3000, 3000, cracked(grain({232, 244, 250}, {190, 216, 232}, 4, 395, 0.1), {250, 254, 255}, 4, 0.06, 396), 235},

                {glass, "Frosted Glass", 1000, 1000, frosted({224, 236, 238}, 70), 200},
                {glass, "Reeded Glass", 600, 600, reeded({206, 226, 228}, 16), 150},
                {glass, "Glass Blocks", 1000, 1000, glassBlocks({178, 208, 214}, 5), 210},
                {glass, "Leaded Glass", 600, 600, [](double u, double v) {
                     const double a = fract((u + v) * 3), b = fract((u - v) * 3);
                     const bool lead = std::min({a, 1 - a, b, 1 - b}) < 0.035;
                     return lead ? Shade{66, 68, 72, 255} : Shade{204, 222, 206, 150} * (0.9 + 0.14 * random(wrapped(whole((u + v) * 3), 3), wrapped(whole((u - v) * 3), 3), 400));
                 }},
                {glass, "Stained Glass", 800, 800, [](double u, double v) {
                     static constexpr Shade shades[] = {{196, 48, 44, 190}, {44, 88, 176, 190}, {238, 186, 56, 190}, {48, 138, 82, 190}, {146, 72, 150, 190}, {226, 226, 214, 170}};
                     const Near n = nearest(u, v, 5, 5, 405, 0.9);
                     return n.border() < 0.06 ? Shade{40, 40, 44, 255} : shades[static_cast<std::size_t>(random(n.x, n.y, 407) * 5.99)] * (0.9 + 0.2 * noise(u, v, 30, 30, 408));
                 }},

                {hatch, "White Paper", 1000, 1000, paper({252, 251, 246}, 0.05)},
                {hatch, "Kraft Paper", 1000, 1000, paper({200, 166, 122}, 0.16)},
                {hatch, "Hatched", 500, 500, hatched(12, false, false, 0.14)},
                {hatch, "Cross Hatched", 500, 500, hatched(12, true, false, 0.12)},
                {hatch, "Dense Hatched", 500, 500, hatched(24, true, false, 0.16)},
                {hatch, "Vertical Strokes", 500, 500, hatched(16, false, true, 0.14)},
                {hatch, "Square Grid", 1000, 1000, hatched(10, true, true, 0.05, {255, 255, 255}, {120, 156, 196})},
                {hatch, "Fine Dots", 500, 500, stippled(24, 0.08, 0.2, {255, 255, 252}, {56, 56, 62})},
                {hatch, "Coarse Dots", 500, 500, stippled(12, 0.1, 0.4, {255, 255, 252}, {56, 56, 62})},
                {hatch, "Blue Wash", 1500, 1500, wash({92, 142, 196}, 410)},
                {hatch, "Green Wash", 1500, 1500, wash({110, 158, 92}, 415)},
                {hatch, "Sepia Wash", 1500, 1500, wash({184, 136, 84}, 420)},
                {hatch, "Cork", 1000, 1000, speckled({{198, 156, 106}, {176, 132, 84}, {214, 176, 126}, {148, 106, 66}}, 40, 425)},
            };
        }();
        return all;
    }

    Color meanOf(const Painter& painter)
    {
        // Places that are spread evenly, but in no grid: a grid would meet the same part of every brick.
        constexpr int MANY = 2000;
        Shade sum{0, 0, 0, 0};
        for (int i = 0; i < MANY; ++i)
        {
            const Shade s = painter(fract(0.5 + i * 0.7548776662466927), fract(0.5 + i * 0.5698402909980532));
            sum = {sum.r + std::clamp(s.r, 0.0, 255.0) * s.a, sum.g + std::clamp(s.g, 0.0, 255.0) * s.a, sum.b + std::clamp(s.b, 0.0, 255.0) * s.a, sum.a + s.a};
        }
        const auto byte = [&](double part) { return static_cast<std::uint8_t>(part / std::max(sum.a, 1e-9)); };
        return {byte(sum.r), byte(sum.g), byte(sum.b), 255};
    }

    Image paint(const Painter& painter, int size, int finer)
    {
        Image image{size, size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4)};
        const auto byte = [](double c) { return static_cast<std::uint8_t>(std::clamp(c, 0.0, 255.0)); };
        const int many = size * finer, places = finer * finer;
        std::size_t to = 0;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
            {
                // Colours count by their alpha, so that holes have none.
                Shade sum{0, 0, 0, 0}, plain{0, 0, 0, 0};
                for (int k = 0; k < places; ++k)
                {
                    const Shade s = painter((x * finer + k % finer + 0.5) / many, (y * finer + k / finer + 0.5) / many);
                    sum = {sum.r + s.r * s.a, sum.g + s.g * s.a, sum.b + s.b * s.a, sum.a + s.a};
                    plain = {plain.r + s.r, plain.g + s.g, plain.b + s.b, 0};
                }
                const bool seen = sum.a > 0;
                image.rgba[to++] = byte(seen ? sum.r / sum.a : plain.r / places);
                image.rgba[to++] = byte(seen ? sum.g / sum.a : plain.g / places);
                image.rgba[to++] = byte(seen ? sum.b / sum.a : plain.b / places);
                image.rgba[to++] = byte(sum.a / places);
            }
        return image;
    }
}
