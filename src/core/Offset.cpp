// SPDX-License-Identifier: MIT
#include "core/Offset.hpp"

#include <algorithm>
#include <cmath>

namespace sketch
{
    namespace
    {
        struct Piece
        {
            Vec2 a, b;
            int source;
            Vec2 way{}; ///< of the path beside it
        };

        double distanceTo(const std::vector<Vec2>& path, bool closed, Vec2 p)
        {
            double nearest = INFINITY;
            for (std::size_t i = 0; i + (closed ? 0 : 1) < path.size(); ++i)
            {
                const Vec2 a = path[i], b = path[(i + 1) % path.size()];
                nearest = std::min(nearest, length(a + (b - a) * nearestOnSegment(a, b, p) - p));
            }
            return nearest;
        }
    }

    std::vector<OffsetPath> offsetPath(const std::vector<Vec2>& given, bool closed, double distance)
    {
        // Points that are twice there have no direction.
        std::vector<Vec2> path;
        std::vector<int> sourceOf;
        for (std::size_t i = 0; i < given.size(); ++i)
            if (path.empty() || length(given[i] - path.back()) > TOLERANCE)
            {
                path.push_back(given[i]);
                sourceOf.push_back(static_cast<int>(i));
            }
            else
                sourceOf.back() = static_cast<int>(i);
        if (closed && path.size() > 1 && length(path.front() - path.back()) <= TOLERANCE)
        {
            path.pop_back();
            sourceOf.pop_back();
        }
        const std::size_t n = path.size(), count = closed ? n : n - 1;
        if (n < (closed ? 3U : 2U) || std::abs(distance) <= TOLERANCE)
            return {};

        const auto direction = [&](std::size_t i) {
            const Vec2 d = path[(i + 1) % n] - path[i];
            return d * (1 / length(d));
        };
        const auto side = [&](std::size_t i) {
            const Vec2 d = direction(i);
            return Vec2{d.y, -d.x} * distance;
        };
        // Every line beside, up to where it meets the next.
        std::vector<Vec2> corners(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            if (!closed && (i == 0 || i == n - 1))
            {
                corners[i] = path[i] + side(i == 0 ? 0 : n - 2);
                continue;
            }
            const std::size_t before = (i + n - 1) % n;
            const Vec2 u = direction(before), v = direction(i), a = path[i] + side(before), b = path[i] + side(i);
            const double turn = cross(u, v);
            corners[i] = std::abs(turn) < 1e-9 ? b : a + u * (cross(b - a, v) / turn);
        }
        std::vector<Piece> raw;
        for (std::size_t i = 0; i < count; ++i)
            if (const Vec2 a = corners[i], b = corners[(i + 1) % n]; length(b - a) > TOLERANCE)
                raw.push_back({a, b, sourceOf[i], direction(i)});

        // Cut where they cross, and keep what is far enough away and goes the right way.
        std::vector<Piece> pieces;
        for (std::size_t i = 0; i < raw.size(); ++i)
        {
            const Vec2 a = raw[i].a, u = raw[i].b - raw[i].a;
            std::vector<double> cuts{0, 1};
            for (std::size_t k = 0; k < raw.size(); ++k)
            {
                if (k == i)
                    continue;
                const Vec2 c = raw[k].a, v = raw[k].b - raw[k].a;
                const double turn = cross(u, v);
                if (std::abs(turn) > 1e-9 * length(u) * length(v))
                {
                    const double s = cross(c - a, v) / turn, t = cross(c - a, u) / turn;
                    if (s > 0 && s < 1 && t > -1e-9 && t < 1 + 1e-9)
                        cuts.push_back(s);
                }
                else
                    for (const Vec2 p : {raw[k].a, raw[k].b})
                        if (const double s = dot(p - a, u) / dot(u, u); s > 0 && s < 1 && length(a + u * s - p) <= TOLERANCE)
                            cuts.push_back(s);
            }
            std::ranges::sort(cuts);
            if (dot(raw[i].way, u) <= 0)
                continue; // it has turned round: the path was too short here
            Vec2 from = a;
            for (std::size_t c = 1; c < cuts.size(); ++c)
            {
                const Vec2 to = a + u * cuts[c];
                if (length(to - from) <= TOLERANCE)
                    continue;
                const Vec2 middle = (from + to) * 0.5;
                if (distanceTo(path, closed, middle) >= std::abs(distance) - 10 * TOLERANCE)
                    pieces.push_back({from, to, raw[i].source});
                from = to;
            }
        }

        // Put together again.
        std::vector<OffsetPath> result;
        std::vector<char> used(pieces.size(), 0);
        const auto follow = [&](std::size_t first) {
            OffsetPath out;
            out.closed = false;
            std::size_t now = first;
            while (true)
            {
                used[now] = 1;
                out.points.push_back(pieces[now].a);
                out.sources.push_back(pieces[now].source);
                if (length(pieces[now].b - pieces[first].a) <= 4 * TOLERANCE)
                {
                    out.closed = true;
                    return out;
                }
                std::size_t next = pieces.size();
                double sharpest = -INFINITY;
                for (std::size_t k = 0; k < pieces.size(); ++k)
                    if (used[k] == 0 && length(pieces[k].a - pieces[now].b) <= 4 * TOLERANCE)
                    {
                        // Where several go on, the one farthest to the side of the offset.
                        const Vec2 u = pieces[now].b - pieces[now].a, v = pieces[k].b - pieces[k].a;
                        const double turn = std::atan2(cross(u, v), dot(u, v)) * (distance > 0 ? -1 : 1);
                        if (turn > sharpest)
                        {
                            sharpest = turn;
                            next = k;
                        }
                    }
                if (next == pieces.size())
                {
                    out.points.push_back(pieces[now].b);
                    return out;
                }
                now = next;
            }
        };
        // Open chains begin where nothing arrives.
        for (const bool loose : {true, false})
            for (std::size_t i = 0; i < pieces.size(); ++i)
            {
                if (used[i] != 0)
                    continue;
                const bool arrives = std::ranges::any_of(pieces, [&](const Piece& p) { return &p != &pieces[i] && length(p.b - pieces[i].a) <= 4 * TOLERANCE; });
                if (loose == arrives)
                    continue;
                OffsetPath out = follow(i);
                if (out.closed != closed)
                    continue; // a remainder of a loop
                // One line in several pieces is one line.
                for (std::size_t k = 0; out.points.size() > (out.closed ? 3U : 2U) && k < out.points.size();)
                {
                    const std::size_t m = out.points.size(), before = (k + m - 1) % m;
                    const bool inner = out.closed || (k > 0 && k + 1 < m);
                    if (inner && k < out.sources.size() && out.sources[before] == out.sources[k])
                    {
                        out.points.erase(out.points.begin() + static_cast<std::ptrdiff_t>(k));
                        out.sources.erase(out.sources.begin() + static_cast<std::ptrdiff_t>(k));
                    }
                    else
                        ++k;
                }
                if (!out.closed || std::abs(doubleArea(out.points)) > 1e-6)
                    result.push_back(std::move(out));
            }
        return result;
    }
}
