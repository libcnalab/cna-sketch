// SPDX-License-Identifier: MIT
#include "core/Math.hpp"

#include <limits>
#include <cmath>
#include <algorithm>
#include <numeric>

namespace sketch
{
    bool Box::isHit(const Ray& ray, double margin) const
    {
        if (isEmpty())
            return false;
        double from = -std::numeric_limits<double>::infinity(), to = std::numeric_limits<double>::infinity();
        const auto slab = [&](double origin, double direction, double a, double b) {
            a -= margin;
            b += margin;
            if (std::abs(direction) < 1e-15)
                return origin >= a && origin <= b;
            double t0 = (a - origin) / direction, t1 = (b - origin) / direction;
            if (t0 > t1)
                std::swap(t0, t1);
            from = std::max(from, t0);
            to = std::min(to, t1);
            return from <= to;
        };
        return slab(ray.origin.x, ray.direction.x, low.x, high.x) && slab(ray.origin.y, ray.direction.y, low.y, high.y) &&
               slab(ray.origin.z, ray.direction.z, low.z, high.z);
    }

    Transform Transform::inverse() const
    {
        const double d = determinant();
        if (d == 0 || !std::isfinite(d))
            return {};
        // The rows of the inverse are cross products of the columns.
        const Vec3 r0 = cross(y, z) / d, r1 = cross(z, x) / d, r2 = cross(x, y) / d;
        Transform i{{r0.x, r1.x, r2.x}, {r0.y, r1.y, r2.y}, {r0.z, r1.z, r2.z}, {}};
        i.t = -i.vector(t);
        return i;
    }

    Vec3 Transform::normal(Vec3 n) const
    {
        const Vec3 image = cross(y, z) * n.x + cross(z, x) * n.y + cross(x, y) * n.z;
        return normalized(isMirrored() ? -image : image);
    }

    Transform rigid(const Transform& t)
    {
        const Vec3 x = normalized(t.x), y = normalized(t.y - x * dot(x, t.y));
        return {x, y, cross(x, y) * (t.isMirrored() ? -1.0 : 1.0), t.t};
    }

    Transform Transform::rotation(Vec3 center, Vec3 axis, double radians)
    {
        const Vec3 a = normalized(axis);
        const double c = std::cos(radians), s = std::sin(radians);
        const auto turn = [&](Vec3 v) { return v * c + cross(a, v) * s + a * (dot(a, v) * (1 - c)); };
        Transform r{turn(X_AXIS), turn(Y_AXIS), turn(Z_AXIS), {}};
        r.t = center - r.vector(center);
        return r;
    }

    Transform Transform::scaling(Vec3 center, Vec3 factors, const std::array<Vec3, 3>& axes)
    {
        const auto scale = [&](Vec3 v) { return axes[0] * (dot(axes[0], v) * factors.x) + axes[1] * (dot(axes[1], v) * factors.y) + axes[2] * (dot(axes[2], v) * factors.z); };
        Transform r{scale(X_AXIS), scale(Y_AXIS), scale(Z_AXIS), {}};
        r.t = center - r.vector(center);
        return r;
    }

    std::optional<std::pair<double, double>> nearestOfLines(Vec3 a, Vec3 u, Vec3 b, Vec3 v)
    {
        const double uu = dot(u, u), uv = dot(u, v), vv = dot(v, v);
        const double det = uu * vv - uv * uv;
        if (det <= 1e-14 * uu * vv)
            return std::nullopt;
        const Vec3 w = b - a;
        const double wu = dot(w, u), wv = dot(w, v);
        return std::pair{(wu * vv - wv * uv) / det, (wu * uv - wv * uu) / det};
    }

    double nearestOnSegment(Vec3 a, Vec3 b, Vec3 p)
    {
        const Vec3 d = b - a;
        const double l = dot(d, d);
        return l > 0 ? std::clamp(dot(p - a, d) / l, 0.0, 1.0) : 0;
    }
    double nearestOnSegment(Vec2 a, Vec2 b, Vec2 p)
    {
        const Vec2 d = b - a;
        const double l = dot(d, d);
        return l > 0 ? std::clamp(dot(p - a, d) / l, 0.0, 1.0) : 0;
    }

    double doubleArea(const std::vector<Vec2>& loop)
    {
        double sum = 0;
        for (std::size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++)
            sum += cross(loop[j] - loop[0], loop[i] - loop[0]);
        return sum;
    }

    bool isInside(const std::vector<Vec2>& loop, Vec2 p)
    {
        bool inside = false;
        for (std::size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++)
        {
            const Vec2 a = loop[i], b = loop[j];
            if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x)
                inside = !inside;
        }
        return inside;
    }

    OutlineFinder::OutlineFinder(const std::vector<const std::vector<Vec2>*>& outlines)
    {
        constexpr double FAR = std::numeric_limits<double>::infinity();
        all_ = {{FAR, FAR}, {-FAR, -FAR}};
        for (const auto* outline : outlines)
        {
            Bounds one{{FAR, FAR}, {-FAR, -FAR}};
            for (const Vec2 p : *outline)
            {
                one.min = {std::min(one.min.x, p.x), std::min(one.min.y, p.y)};
                one.max = {std::max(one.max.x, p.x), std::max(one.max.y, p.y)};
            }
            all_.min = {std::min(all_.min.x, one.min.x), std::min(all_.min.y, one.min.y)};
            all_.max = {std::max(all_.max.x, one.max.x), std::max(all_.max.y, one.max.y)};
            bounds_.push_back(one);
        }
        side_ = std::clamp<std::size_t>(static_cast<std::size_t>(std::sqrt(static_cast<double>(outlines.size()))), 1, 256);
        grid_.resize(side_ * side_);
        for (std::size_t i = 0; i < bounds_.size(); ++i)
            if (const Bounds& one = bounds_[i]; one.min.x <= one.max.x)
                for (std::size_t y = line(one.min.y); y <= line(one.max.y); ++y)
                    for (std::size_t x = column(one.min.x); x <= column(one.max.x); ++x)
                        grid_[y * side_ + x].push_back(i);
    }

    std::size_t OutlineFinder::column(double x) const
    {
        const double width = all_.max.x - all_.min.x;
        return width > 0 ? static_cast<std::size_t>(std::clamp((x - all_.min.x) / width, 0.0, 1.0) * static_cast<double>(side_ - 1)) : 0;
    }

    std::size_t OutlineFinder::line(double y) const
    {
        const double height = all_.max.y - all_.min.y;
        return height > 0 ? static_cast<std::size_t>(std::clamp((y - all_.min.y) / height, 0.0, 1.0) * static_cast<double>(side_ - 1)) : 0;
    }

    std::vector<std::size_t> OutlineFinder::around(Vec2 p) const
    {
        std::vector<std::size_t> found;
        for (const std::size_t i : grid_[line(p.y) * side_ + column(p.x)])
            if (const Bounds& one = bounds_[i]; p.x >= one.min.x && p.x <= one.max.x && p.y >= one.min.y && p.y <= one.max.y)
                found.push_back(i);
        return found;
    }

    Vec3 loopNormal(const std::vector<Vec3>& loop)
    {
        Vec3 n;
        for (std::size_t i = 2; i < loop.size(); ++i)
            n += cross(loop[i - 1] - loop[0], loop[i] - loop[0]);
        return n;
    }

    Plane planeOf(const std::vector<Vec3>& loop)
    {
        Vec3 middle;
        for (const Vec3 p : loop)
            middle += p / static_cast<double>(loop.size());
        const Vec3 normal = loopNormal(loop);
        const Plane usual = Plane::through(middle, normal);
        const auto misses = [&](const Plane& plane) {
            double most = 0;
            for (const Vec3 p : loop)
                most = std::max(most, std::abs(plane.distance(p)));
            return most;
        };
        if (misses(usual) <= TOLERANCE)
            return usual;
        // Where the corners spread least: turned until nothing but the diagonal is left (Jacobi).
        std::array<std::array<double, 3>, 3> spread{};
        std::array<Vec3, 3> axes{Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}};
        for (const Vec3 p : loop)
        {
            const std::array<double, 3> d{p.x - middle.x, p.y - middle.y, p.z - middle.z};
            for (std::size_t i = 0; i < 3; ++i)
                for (std::size_t k = 0; k < 3; ++k)
                    spread[i][k] += d[i] * d[k];
        }
        for (int round = 0; round < 12; ++round)
            for (const auto& [i, k] : {std::pair<std::size_t, std::size_t>{0, 1}, {0, 2}, {1, 2}})
            {
                if (spread[i][k] == 0)
                    continue;
                const double angle = 0.5 * std::atan2(2 * spread[i][k], spread[i][i] - spread[k][k]), c = std::cos(angle), s = std::sin(angle);
                for (std::size_t m = 0; m < 3; ++m)
                {
                    const double a = spread[i][m], b = spread[k][m];
                    spread[i][m] = c * a + s * b;
                    spread[k][m] = c * b - s * a;
                }
                for (std::size_t m = 0; m < 3; ++m)
                {
                    const double a = spread[m][i], b = spread[m][k];
                    spread[m][i] = c * a + s * b;
                    spread[m][k] = c * b - s * a;
                }
                const Vec3 u = axes[i], v = axes[k];
                axes[i] = u * c + v * s;
                axes[k] = v * c - u * s;
            }
        std::size_t least = 0;
        for (std::size_t i = 1; i < 3; ++i)
            if (spread[i][i] < spread[least][least])
                least = i;
        const Plane nearest = Plane::through(middle, dot(axes[least], normal) < 0 ? -axes[least] : axes[least]);
        return misses(nearest) < misses(usual) ? nearest : usual;
    }

    std::optional<Vec2> pointInside(const std::vector<Vec2>& outer, const std::vector<std::vector<Vec2>>& holes)
    {
        // The centre of the triangle with the best thickness; there is always one that is not degenerate.
        std::vector<Vec2> points = outer;
        for (const auto& hole : holes)
            points.insert(points.end(), hole.begin(), hole.end());
        const auto triangles = triangulate(outer, holes);
        double best = 0;
        std::optional<Vec2> found;
        for (std::size_t i = 0; i + 2 < triangles.size(); i += 3)
        {
            const Vec2 a = points[static_cast<std::size_t>(triangles[i])], b = points[static_cast<std::size_t>(triangles[i + 1])], c = points[static_cast<std::size_t>(triangles[i + 2])];
            const double ab = length(b - a), bc = length(c - b), ca = length(a - c), round = ab + bc + ca;
            if (round <= 0)
                continue;
            const double thickness = std::abs(cross(b - a, c - a)) / round; // the radius of the inscribed circle
            if (thickness > best)
            {
                best = thickness;
                found = Vec2{(a.x * bc + b.x * ca + c.x * ab) / round, (a.y * bc + b.y * ca + c.y * ab) / round};
            }
        }
        return found;
    }

    namespace
    {
        /// Ear clipping over a ring of indices in which holes are joined to the outer loop by bridges.
        class EarClipper
        {
        public:
            EarClipper(const std::vector<Vec2>& points, std::vector<int>& out) : points_(points), out_(out) {}

            void add(std::vector<int> outer, std::vector<std::vector<int>> holes)
            {
                // Holes from the right to the left: each finds a visible corner in what is joined already.
                const auto rightmost = [&](const std::vector<int>& hole) {
                    return static_cast<std::size_t>(std::ranges::max_element(hole, [&](int a, int b) { return at(a).x < at(b).x || (at(a).x == at(b).x && at(a).y < at(b).y); }) - hole.begin());
                };
                std::ranges::sort(holes, [&](const auto& a, const auto& b) { return at(a[rightmost(a)]).x > at(b[rightmost(b)]).x; });
                for (const auto& hole : holes)
                    join(outer, hole, rightmost(hole));
                clip(std::move(outer));
            }

        private:
            [[nodiscard]] Vec2 at(int i) const { return points_[static_cast<std::size_t>(i)]; }
            [[nodiscard]] double turn(int a, int b, int c) const { return cross(at(b) - at(a), at(c) - at(a)); }

            void join(std::vector<int>& ring, const std::vector<int>& hole, std::size_t start) const
            {
                const Vec2 m = at(hole[start]);
                // The nearest edge of the ring to the right of the corner.
                double nearest = std::numeric_limits<double>::infinity();
                std::size_t candidate = ring.size();
                for (std::size_t i = 0; i < ring.size(); ++i)
                {
                    const Vec2 a = at(ring[i]), b = at(ring[(i + 1) % ring.size()]);
                    if ((a.y <= m.y && b.y >= m.y) && a.y != b.y)
                    {
                        const double x = a.x + (m.y - a.y) * (b.x - a.x) / (b.y - a.y);
                        if (x >= m.x - 1e-12 && x < nearest)
                        {
                            nearest = x;
                            candidate = a.x > b.x ? i : (i + 1) % ring.size();
                        }
                    }
                }
                if (candidate == ring.size())
                    return; // not inside: nothing sensible can be done
                // Corners in the triangle between the corner, the edge and its end may hide that end: take the one with
                // the least angle to the horizontal then.
                const Vec2 hit{nearest, m.y}, end = at(ring[candidate]);
                double best = std::numeric_limits<double>::infinity(), bestDistance = best;
                std::size_t chosen = candidate;
                const auto inTriangle = [&](Vec2 p) {
                    const double d0 = cross(hit - m, p - m), d1 = cross(end - hit, p - hit), d2 = cross(m - end, p - end);
                    return (d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0);
                };
                for (std::size_t i = 0; i < ring.size(); ++i)
                {
                    const Vec2 p = at(ring[i]);
                    if (p.x < m.x || !(inTriangle(p) || p == end))
                        continue;
                    const std::size_t n = ring.size();
                    if (!locallyInside(ring[(i + n - 1) % n], ring[i], ring[(i + 1) % n], m))
                        continue;
                    const double angle = std::abs(p.y - m.y) / std::max(p.x - m.x, 1e-300), far = length(p - m);
                    if (angle < best || (angle == best && far < bestDistance))
                    {
                        best = angle;
                        bestDistance = far;
                        chosen = i;
                    }
                }
                std::vector<int> joined(ring.begin(), ring.begin() + static_cast<std::ptrdiff_t>(chosen) + 1);
                for (std::size_t i = 0; i <= hole.size(); ++i)
                    joined.push_back(hole[(start + i) % hole.size()]);
                joined.insert(joined.end(), ring.begin() + static_cast<std::ptrdiff_t>(chosen), ring.end());
                ring = std::move(joined);
            }
            /// Whether p lies in the angle of the ring at b.
            [[nodiscard]] bool locallyInside(int a, int b, int c, Vec2 p) const
            {
                const double left = cross(at(b) - at(a), p - at(a)), right = cross(at(c) - at(b), p - at(b));
                return turn(a, b, c) >= 0 ? left >= 0 && right >= 0 : left >= 0 || right >= 0;
            }

            void clip(std::vector<int> ring)
            {
                const auto n = static_cast<int>(ring.size());
                std::vector<int> next(ring.size()), previous(ring.size());
                for (int i = 0; i < n; ++i)
                {
                    next[static_cast<std::size_t>(i)] = (i + 1) % n;
                    previous[static_cast<std::size_t>(i)] = (i + n - 1) % n;
                }
                const auto node = [&](int i) { return ring[static_cast<std::size_t>(i)]; };
                const auto nx = [&](int i) -> int& { return next[static_cast<std::size_t>(i)]; };
                const auto pv = [&](int i) -> int& { return previous[static_cast<std::size_t>(i)]; };
                int left = n, i = 0, waited = 0, strictness = 0;
                while (left > 3)
                {
                    const int a = pv(i), c = nx(i);
                    if (isEar(node(a), node(i), node(c), c, a, next, ring, strictness))
                    {
                        emit(node(a), node(i), node(c));
                        nx(a) = c;
                        pv(c) = a;
                        --left;
                        waited = 0;
                        strictness = 0;
                        i = nx(c); // skipping one gives fewer slivers
                        continue;
                    }
                    i = c;
                    if (++waited > left)
                    {
                        // No proper ear: the ring touches itself. Accept less and less proper ones, so that it ends.
                        waited = 0;
                        if (++strictness > 2)
                            return;
                    }
                }
                if (left == 3)
                    emit(node(pv(i)), node(i), node(nx(i)));
            }
            [[nodiscard]] bool isEar(int a, int b, int c, int from, int to, const std::vector<int>& next, const std::vector<int>& ring, int strictness) const
            {
                const double area = turn(a, b, c);
                if (strictness >= 2)
                    return true;
                if (area < 0 || (area == 0 && strictness == 0 && at(a) != at(c) && at(a) != at(b) && at(b) != at(c)))
                    return false;
                if (area == 0)
                    return true; // a corner on a straight line or a spike: gives a triangle without area, which is not emitted
                const Vec2 pa = at(a), pb = at(b), pc = at(c);
                const double x0 = std::min({pa.x, pb.x, pc.x}), x1 = std::max({pa.x, pb.x, pc.x}), y0 = std::min({pa.y, pb.y, pc.y}), y1 = std::max({pa.y, pb.y, pc.y});
                for (int i = next[static_cast<std::size_t>(from)]; i != to; i = next[static_cast<std::size_t>(i)])
                {
                    const Vec2 p = at(ring[static_cast<std::size_t>(i)]);
                    if (p.x < x0 || p.x > x1 || p.y < y0 || p.y > y1 || p == pa || p == pb || p == pc)
                        continue;
                    if (cross(pb - pa, p - pa) >= 0 && cross(pc - pb, p - pb) >= 0 && cross(pa - pc, p - pc) >= 0)
                        return false;
                }
                return true;
            }
            void emit(int a, int b, int c)
            {
                if (turn(a, b, c) > 0)
                    out_.insert(out_.end(), {a, b, c});
            }

            const std::vector<Vec2>& points_;
            std::vector<int>& out_;
        };
    }

    std::vector<int> triangulate(const std::vector<Vec2>& outer, const std::vector<std::vector<Vec2>>& holes)
    {
        std::vector<int> triangles;
        if (outer.size() < 3)
            return triangles;
        std::vector<Vec2> points = outer;
        const auto ringOf = [&](int first, const std::vector<Vec2>& loop, bool counterClockwise) {
            std::vector<int> ring(loop.size());
            std::iota(ring.begin(), ring.end(), first);
            if ((doubleArea(loop) > 0) != counterClockwise)
                std::ranges::reverse(ring);
            return ring;
        };
        const bool flipped = doubleArea(outer) < 0;
        const auto ring = ringOf(0, outer, true);
        std::vector<std::vector<int>> inner;
        for (const auto& hole : holes)
        {
            if (hole.size() < 3)
                continue;
            inner.push_back(ringOf(static_cast<int>(points.size()), hole, false));
            points.insert(points.end(), hole.begin(), hole.end());
        }
        EarClipper(points, triangles).add(ring, std::move(inner));
        if (flipped)
            for (std::size_t i = 0; i + 2 < triangles.size(); i += 3)
                std::swap(triangles[i + 1], triangles[i + 2]);
        return triangles;
    }
}
