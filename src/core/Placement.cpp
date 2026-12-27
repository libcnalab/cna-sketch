// SPDX-License-Identifier: MIT
#include "core/Placement.hpp"

#include <algorithm>
#include <cmath>

namespace sketch
{
    namespace
    {
        using Matrix3 = std::array<double, 9>;
        Matrix3 product(const Matrix3& a, const Matrix3& b)
        {
            Matrix3 c{};
            for (std::size_t row = 0; row < 3; ++row)
                for (std::size_t column = 0; column < 3; ++column)
                    for (std::size_t k = 0; k < 3; ++k)
                        c[row * 3 + column] += a[row * 3 + k] * b[k * 3 + column];
            return c;
        }
        /// The inverse times the determinant.
        Matrix3 adjugate(const Matrix3& m)
        {
            return {m[4] * m[8] - m[5] * m[7], m[2] * m[7] - m[1] * m[8], m[1] * m[5] - m[2] * m[4], m[5] * m[6] - m[3] * m[8], m[0] * m[8] - m[2] * m[6],
                    m[2] * m[3] - m[0] * m[5], m[3] * m[7] - m[4] * m[6], m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3]};
        }
        Matrix3 affine(const std::array<Vec2, 3>& images)
        {
            const Vec2 o = images[0], a = (images[1] - o) * 0.001, b = (images[2] - o) * 0.001;
            return {a.x, b.x, o.x, a.y, b.y, o.y, 0, 0, 1};
        }
    }

    std::optional<Vec2> Placement::whereIs(Vec2 place) const
    {
        const Matrix3 back = adjugate(m);
        const Vec3 p{back[0] * place.x + back[1] * place.y + back[2], back[3] * place.x + back[4] * place.y + back[5], back[6] * place.x + back[7] * place.y + back[8]};
        if (std::abs(p.z) < 1e-300)
            return std::nullopt;
        const Vec2 found{p.x / p.z, p.y / p.z};
        if (!std::isfinite(found.x) || !std::isfinite(found.y) || raw(found).z <= 0)
            return std::nullopt;
        return found;
    }

    Placement Placement::straight(Vec2 p) const
    {
        const Vec3 r = raw(p);
        const double x = r.x / r.z, y = r.y / r.z;
        Placement one = *this;
        one.m = {(m[0] - x * m[6]) / r.z, (m[1] - x * m[7]) / r.z, 0, (m[3] - y * m[6]) / r.z, (m[4] - y * m[7]) / r.z, 0, 0, 0, 1};
        one.m[2] = x - one.m[0] * p.x - one.m[1] * p.y;
        one.m[5] = y - one.m[3] * p.x - one.m[4] * p.y;
        return one;
    }

    Placement Placement::after(const std::array<Vec2, 3>& images) const
    {
        Placement one = *this;
        one.m = product(m, affine(images));
        return one;
    }

    std::optional<Placement> Placement::movedBy(const std::array<Vec2, 3>& images) const
    {
        const Matrix3 way = affine(images);
        const double d = way[0] * way[4] - way[1] * way[3];
        if (std::abs(d) < 1e-15)
            return std::nullopt;
        Matrix3 back = adjugate(way);
        for (double& value : back)
            value /= d;
        back[6] = back[7] = 0;
        back[8] = 1;
        Placement one = *this;
        one.m = product(m, back);
        return one;
    }

    Placement Placement::mirrored() const
    {
        Placement one = *this;
        for (std::size_t i = 0; i < 3; ++i)
            one.m[i] = -one.m[i];
        return one;
    }

    std::optional<Placement> Placement::between(const std::array<Vec2, 4>& corners, Vec2 low, Vec2 high)
    {
        const auto cross2 = [](Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; };
        double least = INFINITY, most = -INFINITY, size = 0;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const Vec2 a = corners[(i + 1) % 4] - corners[i], b = corners[(i + 2) % 4] - corners[(i + 1) % 4];
            const double turn = cross2(a, b);
            least = std::min(least, turn);
            most = std::max(most, turn);
            size = std::max({size, dot(a, a), dot(b, b)});
        }
        if (!(least * most > 0) || std::min(std::abs(least), std::abs(most)) < 1e-6 * size)
            return std::nullopt;
        // From a square of one to the four points, and from there the way back.
        const Vec2 o = corners[0], r = corners[1], c = corners[2], u = corners[3], a = r - c, b = u - c, s = o - r + c - u;
        double g = cross2(s, b) / cross2(a, b), h = cross2(a, s) / cross2(a, b);
        if (std::abs(g) < 1e-9 && std::abs(h) < 1e-9)
            g = h = 0;
        const Matrix3 back = adjugate({r.x - o.x + g * r.x, u.x - o.x + h * u.x, o.x, r.y - o.y + g * r.y, u.y - o.y + h * u.y, o.y, g, h, 1});
        Placement one;
        one.m = product({high.x - low.x, 0, low.x, 0, high.y - low.y, low.y, 0, 0, 1}, back);
        const Vec2 middle = (o + r + c + u) * 0.25;
        const double depth = g == 0 && h == 0 ? one.m[8] : one.raw(middle).z;
        if (depth == 0)
            return std::nullopt;
        for (double& value : one.m)
            value /= depth;
        if (g == 0 && h == 0)
            one.m[6] = one.m[7] = 0;
        return one;
    }
}
