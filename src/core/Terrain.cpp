// SPDX-License-Identifier: MIT
#include "core/Terrain.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <functional>
#include <map>
#include <numbers>

#include "core/Commands.hpp"
#include "core/Offset.hpp"

namespace sketch::terrain
{
    namespace
    {
        double cross2(Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; }
        double turn(Vec2 a, Vec2 b, Vec2 c) { return cross2(b - a, c - a); }
        Vec2 above(Vec3 p) { return {p.x, p.y}; }

        // ---- triangles between points ------------------------------------------------------------------

        /// Points are put in one after the other; edges flip until no point is in the circle around a triangle.
        class Triangulation
        {
        public:
            struct Triangle
            {
                std::array<int, 3> v;                      ///< counter-clockwise
                std::array<int, 3> across{-1, -1, -1};     ///< the neighbour opposite to each
                std::array<bool, 3> fixed{false, false, false}; ///< whether the edge opposite to each has to stay
            };

            explicit Triangulation(const std::vector<Vec2>& points) : points_(points)
            {
                Vec2 low = points.front(), high = low;
                for (const Vec2 p : points)
                {
                    low = {std::min(low.x, p.x), std::min(low.y, p.y)};
                    high = {std::max(high.x, p.x), std::max(high.y, p.y)};
                }
                size_ = std::max({high.x - low.x, high.y - low.y, 1.0});
                const Vec2 middle = (low + high) * 0.5;
                own_ = static_cast<int>(points.size());
                points_.push_back(middle + Vec2{-600 * size_, -400 * size_});
                points_.push_back(middle + Vec2{600 * size_, -400 * size_});
                points_.push_back(middle + Vec2{0, 700 * size_});
                triangles_.push_back({{own_, own_ + 1, own_ + 2}});
                // Neighbours in the plane follow each other, so that the way to the next one is short.
                std::vector<int> order(points.size());
                for (std::size_t i = 0; i < order.size(); ++i)
                    order[i] = static_cast<int>(i);
                const double strip = size_ / std::max(1.0, std::sqrt(static_cast<double>(points.size()) / 4));
                std::ranges::sort(order, [&](int a, int b) {
                    const auto &p = points_[static_cast<std::size_t>(a)], &q = points_[static_cast<std::size_t>(b)];
                    const long long i = static_cast<long long>((p.x - low.x) / strip), k = static_cast<long long>((q.x - low.x) / strip);
                    if (i != k)
                        return i < k;
                    return p.y != q.y ? (i % 2 == 0 ? p.y < q.y : p.y > q.y) : a < b;
                });
                for (const int p : order)
                    insert(p);
            }

            void demand(int a, int b)
            {
                for (int guard = 0; a != b && guard < own_ + 8; ++guard)
                    a = towards(a, b);
            }

            [[nodiscard]] std::vector<std::array<int, 3>> result() const
            {
                std::vector<std::array<int, 3>> all;
                for (const Triangle& t : triangles_)
                    if (std::ranges::all_of(t.v, [&](int v) { return v < own_; }) && turn(at(t.v[0]), at(t.v[1]), at(t.v[2])) > 1e-9 * size_)
                        all.push_back(t.v);
                return all;
            }

        private:
            [[nodiscard]] Vec2 at(int v) const { return points_[static_cast<std::size_t>(v)]; }
            [[nodiscard]] Triangle& of(int t) { return triangles_[static_cast<std::size_t>(t)]; }
            static std::size_t slot(const std::array<int, 3>& in, int value) { return static_cast<std::size_t>(std::ranges::find(in, value) - in.begin()); }

            void relink(int neighbour, int before, int after)
            {
                if (neighbour >= 0)
                    of(neighbour).across[slot(of(neighbour).across, before)] = after;
            }

            int find(Vec2 p)
            {
                int t = last_;
                for (std::size_t steps = 0; steps < triangles_.size() + 8; ++steps)
                {
                    const Triangle& now = of(t);
                    int next = -1;
                    double worst = -1e-12 * size_ * size_;
                    for (std::size_t i = 0; i < 3; ++i)
                        if (const double side = turn(at(now.v[(i + 1) % 3]), at(now.v[(i + 2) % 3]), p); side < worst && now.across[i] >= 0)
                        {
                            worst = side;
                            next = now.across[i];
                        }
                    if (next < 0)
                        return t;
                    t = next;
                }
                return t;
            }

            void insert(int p)
            {
                const int t = find(at(p));
                const Triangle old = of(t);
                // On an edge or nearly so, the flat triangle that comes out is turned away by a flip at once.
                const int b = static_cast<int>(triangles_.size()), c = b + 1;
                of(t) = {{old.v[0], old.v[1], p}, {b, c, old.across[2]}, {false, false, old.fixed[2]}};
                triangles_.push_back({{old.v[1], old.v[2], p}, {c, t, old.across[0]}, {false, false, old.fixed[0]}});
                triangles_.push_back({{old.v[2], old.v[0], p}, {t, b, old.across[1]}, {false, false, old.fixed[1]}});
                relink(old.across[0], t, b);
                relink(old.across[1], t, c);
                last_ = t;
                std::vector<std::pair<int, int>> open{{t, p}, {b, p}, {c, p}};
                for (std::size_t guard = 0; !open.empty() && guard < 100000; ++guard)
                {
                    const auto [one, tip] = open.back();
                    open.pop_back();
                    const std::size_t i = slot(of(one).v, tip);
                    if (i > 2)
                        continue;
                    const int other = of(one).across[i];
                    if (other < 0 || of(one).fixed[i])
                        continue;
                    const int far = of(other).v[slot(of(other).across, one)];
                    const bool flat = turn(at(of(one).v[0]), at(of(one).v[1]), at(of(one).v[2])) <= 1e-9 * size_;
                    if ((flat || inCircle(of(one).v, at(far))) && turnAround(one, i))
                    {
                        open.emplace_back(one, tip);
                        open.emplace_back(other, tip);
                    }
                }
            }

            [[nodiscard]] bool inCircle(const std::array<int, 3>& v, Vec2 p) const
            {
                const Vec2 a = at(v[0]) - p, b = at(v[1]) - p, c = at(v[2]) - p;
                const double det = dot(a, a) * cross2(b, c) - dot(b, b) * cross2(a, c) + dot(c, c) * cross2(a, b);
                return det > 1e-12 * (dot(a, a) + dot(b, b) + dot(c, c)) * (std::abs(cross2(b, c)) + std::abs(cross2(a, c)) + std::abs(cross2(a, b)));
            }

            /// Exchanges the edge opposite to a corner for the other one across both triangles, if they form a convex shape.
            bool turnAround(int one, std::size_t i)
            {
                const Triangle a = of(one);
                const int other = a.across[i];
                const Triangle b = of(other);
                const std::size_t k = slot(b.across, one);
                const int tip = a.v[i], from = a.v[(i + 1) % 3], to = a.v[(i + 2) % 3], far = b.v[k];
                const double least = 1e-10 * size_;
                if (turn(at(tip), at(from), at(far)) <= least || turn(at(tip), at(far), at(to)) <= least)
                    return false;
                // b has its corners in the order far, to, from.
                of(one) = {{tip, from, far}, {b.across[(k + 1) % 3], other, a.across[(i + 2) % 3]}, {b.fixed[(k + 1) % 3], false, a.fixed[(i + 2) % 3]}};
                of(other) = {{tip, far, to}, {b.across[(k + 2) % 3], a.across[(i + 1) % 3], one}, {b.fixed[(k + 2) % 3], a.fixed[(i + 1) % 3], false}};
                relink(b.across[(k + 1) % 3], other, one);
                relink(a.across[(i + 1) % 3], one, other);
                return true;
            }

            void fix(int t, std::size_t i)
            {
                of(t).fixed[i] = true;
                if (const int other = of(t).across[i]; other >= 0)
                    of(other).fixed[slot(of(other).across, t)] = true;
            }

            /// Makes an edge from a on the way to b. @return where it ends: at b, or at a point that lies between
            int towards(int a, int b)
            {
                const Vec2 p = at(a), q = at(b);
                const double near = 1e-9 * length(q - p) * size_;
                std::deque<std::pair<int, int>> crossed;
                int end = b, start = -1;
                std::size_t edge = 0;
                for (int t = 0; t < static_cast<int>(triangles_.size()) && start < 0; ++t)
                {
                    const std::size_t i = slot(of(t).v, a);
                    if (i > 2)
                        continue;
                    const int u = of(t).v[(i + 1) % 3], w = of(t).v[(i + 2) % 3];
                    for (const auto& [v, side] : {std::pair{u, (i + 2) % 3}, {w, (i + 1) % 3}})
                        if (v == b || (std::abs(turn(p, q, at(v))) <= near && dot(at(v) - p, q - p) > 0 && dot(at(v) - q, q - p) <= 0))
                        {
                            fix(t, side);
                            return v;
                        }
                    if (turn(p, q, at(u)) < 0 && turn(p, q, at(w)) > 0)
                    {
                        start = t;
                        edge = i;
                    }
                }
                if (start < 0)
                    return b;
                for (int t = start; t >= 0;)
                {
                    const int u = of(t).v[(edge + 1) % 3], w = of(t).v[(edge + 2) % 3], other = of(t).across[edge];
                    if (other < 0 || of(t).fixed[edge])
                        return b; // it would cross another line that has to stay
                    crossed.emplace_back(u, w);
                    const int far = of(other).v[slot(of(other).across, t)];
                    const double side = turn(p, q, at(far));
                    if (far == b || std::abs(side) <= near)
                    {
                        end = far;
                        break;
                    }
                    edge = slot(of(other).v, side > 0 ? w : u);
                    t = other;
                }
                for (std::size_t guard = crossed.size() * crossed.size() * 4 + 64; !crossed.empty() && guard > 0; --guard)
                {
                    const auto [u, w] = crossed.front();
                    crossed.pop_front();
                    const auto [t, i] = between(u, w);
                    if (t < 0)
                        continue;
                    const int tip = of(t).v[i], far = of(of(t).across[i]).v[slot(of(of(t).across[i]).across, t)];
                    if (!turnAround(t, i))
                        crossed.emplace_back(u, w);
                    else if (tip != a && tip != end && far != a && far != end && (turn(p, at(end), at(tip)) > 0) != (turn(p, at(end), at(far)) > 0))
                        crossed.emplace_back(tip, far);
                }
                if (const auto [t, i] = between(a, end); t >= 0)
                    fix(t, i);
                return end;
            }

            /// A triangle with this edge, and the corner opposite to it.
            std::pair<int, std::size_t> between(int u, int w)
            {
                for (int t = 0; t < static_cast<int>(triangles_.size()); ++t)
                {
                    const std::size_t i = slot(of(t).v, u), k = slot(of(t).v, w);
                    if (i < 3 && k < 3 && of(t).across[3 - i - k] >= 0)
                        return {t, 3 - i - k};
                }
                return {-1, 0};
            }

            std::vector<Vec2> points_;
            std::vector<Triangle> triangles_;
            double size_ = 1;
            int own_ = 0, last_ = 0;
        };

        // ---- faces -------------------------------------------------------------------------------------

        void soften(Mesh& mesh, Id edge)
        {
            if (edge != NONE)
                mesh.edges[edge].soft = mesh.edges[edge].smooth = true;
        }

        /// A triangle in the place of a part of a face; new lines are soft.
        Id addPiece(Mesh& mesh, const std::array<Id, 3>& corners, const FaceLook& look)
        {
            std::array<bool, 3> there{};
            for (std::size_t i = 0; i < 3; ++i)
                there[i] = mesh.findEdge(corners[i], corners[(i + 1) % 3]) != NONE;
            const Id made = mesh.addFace({corners[0], corners[1], corners[2]}, {}, look);
            if (made != NONE)
                for (std::size_t i = 0; i < 3; ++i)
                    if (!there[i])
                        soften(mesh, mesh.findEdge(corners[i], corners[(i + 1) % 3]));
            return made;
        }

        void cutIntoTriangles(Mesh& mesh, Id face)
        {
            if (mesh.faces[face].outer.size() == 3 && mesh.faces[face].holes.empty())
                return;
            const auto corners = mesh.triangleVertices(face);
            const FaceLook look = mesh.faces[face].look;
            mesh.removeFace(face);
            for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                addPiece(mesh, {corners[i], corners[i + 1], corners[i + 2]}, look);
        }

        std::set<Id> facesAt(const Mesh& mesh, Id vertex)
        {
            std::set<Id> all;
            for (const Id e : mesh.vertices[vertex].edges)
                all.insert(mesh.edges[e].faces.begin(), mesh.edges[e].faces.end());
            return all;
        }

        Vec3 middleOf(const Mesh& mesh, Id face)
        {
            const auto corners = mesh.triangles(face);
            double most = -1;
            Vec3 middle;
            for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                if (const double area = std::abs(turn(above(corners[i]), above(corners[i + 1]), above(corners[i + 2]))); area > most)
                {
                    most = area;
                    middle = (corners[i] + corners[i + 1] + corners[i + 2]) / 3;
                }
            return middle;
        }

        bool isIn(const Outline& outline, Vec2 p)
        {
            bool inside = false;
            for (std::size_t i = 0; i < outline.size(); ++i)
            {
                const Vec2 a = outline[i], b = outline[(i + 1) % outline.size()];
                if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (p.y - a.y) / (b.y - a.y) * (b.x - a.x))
                    inside = !inside;
            }
            return inside;
        }

        double areaOf(const Outline& outline)
        {
            double sum = 0;
            for (std::size_t i = 0; i < outline.size(); ++i)
                sum += cross2(outline[i], outline[(i + 1) % outline.size()]) / 2;
            return sum;
        }

        /// The outer borders of those pieces of a flat mesh that are covered, taken together.
        std::vector<Outline> outerBorders(Mesh& mesh, const std::function<bool(Vec2)>& covered)
        {
            for (const Id f : mesh.faces.ids().list())
                if (!covered(above(middleOf(mesh, f))))
                    mesh.removeFace(f);
            std::vector<Id> inner;
            for (const Id e : mesh.edges.ids())
                if (mesh.edges[e].faces.size() == 2)
                    inner.push_back(e);
            mesh.erase(inner, {});
            std::vector<Outline> all;
            for (const Id f : mesh.faces.ids())
            {
                Outline outline;
                for (const Vec3 p : mesh.points(mesh.faces[f].outer))
                    outline.push_back(above(p));
                if (areaOf(outline) < 0)
                    std::ranges::reverse(outline);
                all.push_back(std::move(outline));
            }
            // One within a hole of another belongs to it.
            std::vector<Outline> outer;
            for (std::size_t i = 0; i < all.size(); ++i)
            {
                bool within = false;
                for (std::size_t k = 0; k < all.size(); ++k)
                    within = within || (i != k && areaOf(all[k]) > areaOf(all[i]) && isIn(all[k], (all[i][0] + all[i][1]) * 0.5) && isIn(all[k], (all[i][1] + all[i][2]) * 0.5));
                if (!within)
                    outer.push_back(all[i]);
            }
            return outer;
        }

        /// The outer borders of all of them together. @param loops even-odd by group
        std::vector<Outline> united(const std::vector<std::vector<Outline>>& groups)
        {
            Mesh mesh;
            for (const auto& loops : groups)
                for (const Outline& loop : loops)
                {
                    std::vector<Vec3> path;
                    for (const Vec2 p : loop)
                        path.push_back({p.x, p.y, 0});
                    mesh.addPath(path, true, {});
                }
            return outerBorders(mesh, [&](Vec2 p) {
                return std::ranges::any_of(groups, [&](const auto& loops) { return std::ranges::count_if(loops, [&](const Outline& loop) { return isIn(loop, p); }) % 2 == 1; });
            });
        }
    }

    std::vector<std::array<int, 3>> triangulated(const std::vector<Vec2>& points, const std::vector<std::pair<int, int>>& lines)
    {
        if (points.size() < 3)
            return {};
        Triangulation all(points);
        for (const auto& [a, b] : lines)
            all.demand(a, b);
        return all.result();
    }

    Mesh grid(double width, double depth, double step)
    {
        Mesh mesh;
        const double turnedWidth = std::abs(width), turnedDepth = std::abs(depth);
        const auto nx = static_cast<int>(std::floor(turnedWidth / step + 0.5)), ny = static_cast<int>(std::floor(turnedDepth / step + 0.5));
        if (!(step > TOLERANCE) || nx < 1 || ny < 1 || static_cast<double>(nx) * ny > 40000)
            return mesh;
        const double left = width < 0 ? -nx * step : 0, front = depth < 0 ? -ny * step : 0;
        std::vector<Id> at;
        for (int y = 0; y <= ny; ++y)
            for (int x = 0; x <= nx; ++x)
                at.push_back(mesh.addVertex({left + x * step, front + y * step, 0}));
        for (int y = 0; y < ny; ++y)
            for (int x = 0; x < nx; ++x)
            {
                const auto corner = [&](int i, int k) { return at[static_cast<std::size_t>((y + k) * (nx + 1) + x + i)]; };
                mesh.addFace({corner(0, 0), corner(1, 0), corner(1, 1)}, {});
                mesh.addFace({corner(0, 0), corner(1, 1), corner(0, 1)}, {});
                soften(mesh, mesh.findEdge(corner(0, 0), corner(1, 1)));
            }
        return mesh;
    }

    Mesh fromContours(const Lines& lines)
    {
        // Of points over each other the first counts.
        std::vector<Vec2> flat;
        std::vector<double> heights;
        std::map<std::pair<long long, long long>, std::vector<int>> cells;
        constexpr double CELL = 0.1;
        const auto point = [&](Vec3 p) {
            const long long x = std::llround(p.x / CELL), y = std::llround(p.y / CELL);
            for (long long i = x - 1; i <= x + 1; ++i)
                for (long long k = y - 1; k <= y + 1; ++k)
                    if (const auto some = cells.find({i, k}); some != cells.end())
                        for (const int one : some->second)
                            if (length(flat[static_cast<std::size_t>(one)] - above(p)) < CELL / 2)
                                return one;
            const int made = static_cast<int>(flat.size());
            flat.push_back(above(p));
            heights.push_back(p.z);
            cells[{x, y}].push_back(made);
            return made;
        };
        std::vector<std::pair<int, int>> between;
        for (const auto& [a, b] : lines)
            if (const int i = point(a), k = point(b); i != k)
                between.emplace_back(i, k);
        Mesh mesh;
        std::map<int, Id> vertexOf;
        for (const auto& t : triangulated(flat, between))
        {
            std::array<Id, 3> corners{};
            for (std::size_t i = 0; i < 3; ++i)
            {
                const auto [at, fresh] = vertexOf.try_emplace(t[i], NONE);
                if (fresh)
                    at->second = mesh.addVertex({flat[static_cast<std::size_t>(t[i])].x, flat[static_cast<std::size_t>(t[i])].y, heights[static_cast<std::size_t>(t[i])]});
                corners[i] = at->second;
            }
            mesh.addFace({corners[0], corners[1], corners[2]}, {});
        }
        for (const Id e : mesh.edges.ids())
            if (mesh.edges[e].faces.size() == 2)
                soften(mesh, e);
        return mesh;
    }

    double awayFrom(const Lines& lines, Vec3 p)
    {
        double nearest = std::numeric_limits<double>::infinity();
        for (const auto& [from, to] : lines)
        {
            const Vec2 a = above(from), way = above(to) - a, d = above(p) - a;
            const double whole = dot(way, way), t = whole > 0 ? std::clamp(dot(d, way) / whole, 0.0, 1.0) : 0;
            nearest = std::min(nearest, length(d - way * t));
        }
        return nearest;
    }

    bool smoove(Mesh& mesh, Vec3 center, double radius, double by) { return smoove(mesh, Lines{{center, center}}, radius, by); }

    bool smoove(Mesh& mesh, const Lines& along, double radius, double by)
    {
        if (radius <= TOLERANCE || std::abs(by) <= TOLERANCE)
            return false;
        std::map<Id, double> moved;
        std::set<Id> faces;
        for (const Id v : mesh.vertices.ids())
            if (const double away = awayFrom(along, mesh.position(v)); away < radius)
            {
                moved[v] = by * 0.5 * (1 + std::cos(std::numbers::pi * away / radius));
                faces.merge(facesAt(mesh, v));
            }
        for (const Id f : faces)
            cutIntoTriangles(mesh, f);
        for (const auto& [v, up] : moved)
            mesh.vertices[v].position.z += up;
        faces.clear();
        for (const auto& [v, _] : moved)
            faces.merge(facesAt(mesh, v));
        for (const Id f : faces)
        {
            Face& face = mesh.faces[f];
            const auto p = mesh.points(face.outer);
            face.plane = Plane::through((p[0] + p[1] + p[2]) / 3, cross(p[1] - p[0], p[2] - p[0]));
        }
        return !moved.empty();
    }

    std::size_t drape(Mesh& mesh, const Lines& lines)
    {
        const Box box = mesh.bounds();
        if (box.isEmpty())
            return 0;
        solids::Segments pieces;
        std::vector<solids::Flat> ground;
        for (const Id f : mesh.faces.ids())
            if (std::abs(mesh.faces[f].plane.normal.z) > 1e-4)
                ground.push_back(solids::flatOf(mesh, f));
        for (const auto& [from, to] : lines)
        {
            const Vec3 a{from.x, from.y, 0}, b{to.x, to.y, 0};
            if (distance(a, b) <= TOLERANCE)
                continue;
            solids::Flat curtain;
            const Vec3 low = Z_AXIS * (box.low.z - 100), high = Z_AXIS * (box.high.z + 100);
            const std::array<Vec3, 4> corners{a + low, b + low, b + high, a + high};
            for (std::size_t i = 0; i < 4; ++i)
            {
                curtain.border.emplace_back(corners[i], corners[(i + 1) % 4]);
                curtain.box.add(corners[i]);
            }
            curtain.plane = Plane::through(a, normalized(cross(b - a, Z_AXIS)));
            for (const auto& face : ground)
                solids::meet(face, curtain, pieces);
        }
        Mesh::Drawing drawing;
        drawing.makeFaces = false;
        std::size_t count = 0;
        for (const auto& [a, b] : pieces)
        {
            const Id p = mesh.findVertex(a), q = mesh.findVertex(b);
            if (const Id there = p != NONE && q != NONE ? mesh.findEdge(p, q) : NONE; there != NONE)
                mesh.edges[there].soft = mesh.edges[there].smooth = false; // it lies on a line that is there already
            else
            {
                const Vec3 ends[]{a, b};
                mesh.addPath(ends, false, drawing);
            }
            ++count;
        }
        return count;
    }

    namespace
    {
        /// The triangles that a face, which may be more than one, is divided into.
        std::set<Id> trianglesIn(Mesh& mesh, Id face)
        {
            if (mesh.faces[face].outer.size() == 3 && mesh.faces[face].holes.empty())
                return {face};
            const auto corners = mesh.triangleVertices(face);
            const FaceLook look = mesh.faces[face].look;
            mesh.removeFace(face);
            std::set<Id> all;
            for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                if (const Id made = addPiece(mesh, {corners[i], corners[i + 1], corners[i + 2]}, look); made != NONE)
                    all.insert(made);
            return all;
        }
    }

    bool refine(Mesh& mesh, const std::set<Id>& chosen)
    {
        std::set<Id> faces, split;
        for (const Id f : chosen)
            if (mesh.faces.has(f))
                faces.merge(trianglesIn(mesh, f));
        for (const Id f : faces)
            for (const Id e : mesh.faceEdges(f))
                split.insert(e);
        std::set<Id> around, touched = faces;
        for (const Id e : split)
            for (const Id g : mesh.edges[e].faces)
                if (!faces.contains(g))
                    around.insert(g);
        for (const Id g : around)
            touched.merge(trianglesIn(mesh, g));
        struct Old
        {
            Loop corners;
            FaceLook look;
        };
        std::vector<Old> old;
        for (const Id f : touched)
        {
            old.push_back({mesh.faces[f].outer, mesh.faces[f].look});
            mesh.removeFace(f);
        }
        const auto key = [](Id a, Id b) { return std::pair{std::min(a, b), std::max(a, b)}; };
        std::map<std::pair<Id, Id>, Id> halves;
        for (const Id e : split)
        {
            const Edge like = mesh.edges[e];
            const auto [a, b] = mesh.ends(e);
            const Id middle = halves[key(like.a, like.b)] = mesh.addVertex(lerp(a, b, 0.5));
            for (const Id end : {like.a, like.b})
            {
                Edge& half = mesh.edges[mesh.addEdge(end, middle)];
                half.layer = like.layer;
                half.material = like.material;
                half.soft = like.soft;
                half.smooth = like.smooth;
                half.hidden = like.hidden;
            }
            mesh.removeEdge(e);
        }
        for (const auto& [corners, look] : old)
        {
            std::array<Id, 3> middles{};
            int count = 0;
            for (std::size_t i = 0; i < 3; ++i)
            {
                const auto at = halves.find(key(corners[i], corners[(i + 1) % 3]));
                middles[i] = at == halves.end() ? NONE : at->second;
                count += middles[i] != NONE ? 1 : 0;
            }
            if (count == 3)
            {
                for (std::size_t i = 0; i < 3; ++i)
                    addPiece(mesh, {corners[i], middles[i], middles[(i + 2) % 3]}, look);
                addPiece(mesh, {middles[0], middles[1], middles[2]}, look);
                continue;
            }
            // Around a corner beside a divided side, so that no piece is flat.
            std::vector<Id> ring;
            for (std::size_t i = 0; i < 3; ++i)
            {
                ring.push_back(corners[i]);
                if (middles[i] != NONE)
                    ring.push_back(middles[i]);
            }
            std::size_t start = 0;
            for (std::size_t i = 0; i < ring.size(); ++i)
                if (count == 1 ? ring[i] == middles[0] || ring[i] == middles[1] || ring[i] == middles[2] : false)
                    start = i;
            if (count == 2)
                for (std::size_t i = 0; i < 3; ++i)
                    if (middles[i] != NONE && middles[(i + 1) % 3] != NONE)
                        start = static_cast<std::size_t>(std::ranges::find(ring, middles[i]) - ring.begin());
            for (std::size_t i = 1; i + 1 < ring.size(); ++i)
                addPiece(mesh, {ring[start], ring[(start + i) % ring.size()], ring[(start + i + 1) % ring.size()]}, look);
        }
        return !old.empty();
    }

    Id addPoint(Mesh& mesh, Id face, Vec3 at)
    {
        if (!mesh.faces.has(face) || !mesh.faceContains(face, at, false))
            return NONE;
        for (const Id f : trianglesIn(mesh, face))
        {
            if (!mesh.faceContains(f, at, false))
                continue;
            const Loop corners = mesh.faces[f].outer;
            const FaceLook look = mesh.faces[f].look;
            mesh.removeFace(f);
            const Id made = mesh.addVertex(at);
            for (std::size_t i = 0; i < 3; ++i)
                addPiece(mesh, {corners[i], corners[(i + 1) % 3], made}, look);
            return made;
        }
        return NONE;
    }

    Id flip(Mesh& mesh, Id edge)
    {
        if (!mesh.edges.has(edge) || mesh.edges[edge].faces.size() != 2)
            return NONE;
        const Edge like = mesh.edges[edge];
        std::array<Id, 2> far{NONE, NONE};
        bool forward = true;
        std::array<FaceLook, 2> looks;
        for (std::size_t i = 0; i < 2; ++i)
        {
            const Face& face = mesh.faces[like.faces[i]];
            if (face.outer.size() != 3 || !face.holes.empty())
                return NONE;
            looks[i] = face.look;
            for (std::size_t k = 0; k < 3; ++k)
                if (face.outer[k] != like.a && face.outer[k] != like.b)
                {
                    far[i] = face.outer[k];
                    if (i == 0)
                        forward = face.outer[(k + 1) % 3] == like.a;
                }
        }
        if (far[0] == far[1] || mesh.findEdge(far[0], far[1]) != NONE)
            return NONE;
        // Seen from where both are seen, the four corners have to be convex.
        const Vec3 normal = normalized(mesh.faces[like.faces[0]].plane.normal + mesh.faces[like.faces[1]].plane.normal * (dot(mesh.faces[like.faces[0]].plane.normal, mesh.faces[like.faces[1]].plane.normal) < 0 ? -1.0 : 1.0));
        const Vec3 p = mesh.position(far[0]), q = mesh.position(far[1]), a = mesh.position(like.a), b = mesh.position(like.b);
        const double one = dot(cross(q - p, a - p), normal), other = dot(cross(q - p, b - p), normal);
        const double least = 1e-6 * length(q - p) * length(b - a);
        if (one * other >= 0 || std::abs(one) < least || std::abs(other) < least)
            return NONE;
        mesh.removeFace(like.faces[0]);
        mesh.removeFace(like.faces[1]);
        const Id from = forward ? like.a : like.b, to = forward ? like.b : like.a;
        mesh.addFace({far[0], from, far[1]}, {}, looks[0]);
        mesh.addFace({far[0], far[1], to}, {}, looks[1]);
        mesh.removeEdge(edge);
        const Id made = mesh.findEdge(far[0], far[1]);
        Edge& line = mesh.edges[made];
        line.layer = like.layer;
        line.material = like.material;
        line.soft = like.soft;
        line.smooth = like.smooth;
        line.hidden = like.hidden;
        return made;
    }

    // ---- Stamp -------------------------------------------------------------------------------------

    std::vector<Outline> footprintOf(const std::vector<solids::Flat>& faces)
    {
        double low = std::numeric_limits<double>::infinity();
        for (const auto& face : faces)
            low = std::min(low, face.box.low.z);
        // Every face is gone around with its inside on the left. Where two faces meet, the line between them is gone along
        // once in each direction and does not matter: of a ground of many triangles only its rim is left.
        std::map<std::array<double, 4>, int> ways;
        const auto take = [&](bool lowest) {
            for (const auto& face : faces)
            {
                if (std::abs(face.plane.normal.z) < 1e-4 || (lowest && face.box.high.z > low + TOLERANCE))
                    continue;
                std::vector<Outline> loops;
                Vec3 end;
                for (const auto& [a, b] : face.border)
                {
                    if (loops.empty() || !(end == a))
                        loops.emplace_back();
                    loops.back().push_back(above(a));
                    end = b;
                }
                const auto outer = std::ranges::max_element(loops, {}, [](const Outline& loop) { return std::abs(areaOf(loop)); });
                for (auto loop = loops.begin(); loop != loops.end(); ++loop)
                {
                    if ((areaOf(*loop) > 0) != (loop == outer))
                        std::ranges::reverse(*loop);
                    for (std::size_t k = 0; k < loop->size(); ++k)
                    {
                        const Vec2 a = (*loop)[k], b = (*loop)[(k + 1) % loop->size()];
                        if (const auto back = ways.find({b.x, b.y, a.x, a.y}); back == ways.end())
                            ++ways[{a.x, a.y, b.x, b.y}];
                        else if (--back->second == 0)
                            ways.erase(back);
                    }
                }
            }
        };
        take(true);
        if (ways.empty())
            take(false);
        Mesh mesh;
        for (const auto& [way, count] : ways)
        {
            const Vec3 path[]{{way[0], way[1], 0}, {way[2], way[3], 0}};
            mesh.addPath(path, false, {});
        }
        return outerBorders(mesh, [&](Vec2 p) {
            int around = 0; // how many faces are over it
            for (const auto& [way, count] : ways)
            {
                const Vec2 a{way[0], way[1]}, b{way[2], way[3]};
                if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y))
                    around += (b.y > a.y ? 1 : -1) * count;
            }
            return around != 0;
        });
    }

    std::string stamp(Mesh& mesh, const std::vector<Outline>& footprint, double height, double around)
    {
        if (footprint.empty())
            return "What is stamped has no area seen from above.";
        around = std::max(around, 1.0);
        std::vector<std::vector<Outline>> wide;
        for (const Outline& one : footprint)
            for (const auto& path : offsetPath(one, true, around))
                wide.push_back({path.points});
        const std::vector<Outline> borders = united(wide);
        if (borders.empty())
            return "There is no way around it at this distance.";
        const auto covered = [&](Vec2 p) { return std::ranges::any_of(borders, [&](const Outline& border) { return isIn(border, p); }); };

        Mesh ground = mesh;
        Lines lines;
        for (const Outline& border : borders)
            for (std::size_t i = 0; i < border.size(); ++i)
            {
                const Vec2 a = border[i], b = border[(i + 1) % border.size()];
                lines.push_back({{a.x, a.y, 0}, {b.x, b.y, 0}});
            }
        (void)drape(ground, lines);

        // What is within goes. Lines that are passed in one direction only are its border.
        std::set<std::pair<Id, Id>> open;
        std::vector<Id> gone;
        double area = 0;
        FaceLook look;
        for (const Id f : ground.faces.ids())
        {
            const Face& face = ground.faces[f];
            if (std::abs(face.plane.normal.z) <= 1e-4 || !covered(above(middleOf(ground, f))))
                continue;
            gone.push_back(f);
            look = face.look;
            std::vector<Loop> loops{face.outer};
            loops.insert(loops.end(), face.holes.begin(), face.holes.end());
            for (Loop& loop : loops)
            {
                if (face.plane.normal.z < 0)
                    std::ranges::reverse(loop);
                for (std::size_t i = 0; i < loop.size(); ++i)
                {
                    const Vec2 a = above(ground.position(loop[i])), b = above(ground.position(loop[(i + 1) % loop.size()]));
                    area += cross2(a, b) / 2;
                    if (open.erase({loop[(i + 1) % loop.size()], loop[i]}) == 0)
                        open.insert({loop[i], loop[(i + 1) % loop.size()]});
                }
            }
        }
        double whole = 0;
        for (const Outline& border : borders)
            whole += areaOf(border);
        static constexpr const char* OUTSIDE = "The stamp and what is around it have to lie wholly over the ground.";
        if (std::abs(area - whole) > 0.002 * whole)
            return OUTSIDE;
        look.frontPlacement.reset();
        look.backPlacement.reset();
        std::map<Id, Id> next;
        for (const auto& [a, b] : open)
            next[a] = b;
        if (next.size() != open.size())
            return OUTSIDE;
        std::set<Id> inner;
        for (const Id f : gone)
        {
            for (const Id e : ground.faceEdges(f))
                inner.insert(e);
            ground.removeFace(f);
        }
        std::vector<Loop> rings;
        while (!next.empty())
        {
            Loop loop;
            for (auto at = next.begin(); at != next.end(); at = next.find(loop.back()))
            {
                if (loop.empty())
                    loop.push_back(at->first);
                loop.push_back(at->second);
                next.erase(at);
            }
            loop.pop_back();
            rings.push_back(std::move(loop));
        }
        std::set<Id> border;
        for (const Loop& ring : rings)
            for (std::size_t i = 0; i < ring.size(); ++i)
                border.insert(ground.findEdge(ring[i], ring[(i + 1) % ring.size()]));
        for (const Id e : inner)
            if (ground.edges.has(e) && ground.edges[e].faces.empty() && !border.contains(e))
                ground.removeEdge(e);

        std::vector<Loop> pads;
        for (const Outline& one : footprint)
        {
            Loop pad;
            for (const Vec2 p : one)
                pad.push_back(ground.addVertex({p.x, p.y, height}));
            pads.push_back(std::move(pad));
        }
        for (const Loop& ring : rings)
        {
            std::vector<Id> corners = ring;
            Outline outer;
            for (const Id v : ring)
                outer.push_back(above(ground.position(v)));
            if (areaOf(outer) <= 0)
                return OUTSIDE;
            std::vector<Outline> holes;
            for (std::size_t i = 0; i < pads.size(); ++i)
                if (isIn(outer, footprint[i][0]))
                {
                    holes.push_back(footprint[i]);
                    std::ranges::reverse(holes.back());
                    corners.insert(corners.end(), pads[i].rbegin(), pads[i].rend());
                }
            const auto pieces = triangulate(outer, holes);
            for (std::size_t i = 0; i + 2 < pieces.size(); i += 3)
                addPiece(ground, {corners[static_cast<std::size_t>(pieces[i])], corners[static_cast<std::size_t>(pieces[i + 1])], corners[static_cast<std::size_t>(pieces[i + 2])]}, look);
        }
        for (const Loop& pad : pads)
        {
            ground.addFace(pad, {}, look);
            for (std::size_t i = 0; i < pad.size(); ++i)
                if (const Id e = ground.findEdge(pad[i], pad[(i + 1) % pad.size()]); e != NONE)
                    ground.edges[e].soft = ground.edges[e].smooth = false;
        }
        mesh = std::move(ground);
        return {};
    }
}

namespace sketch::commands
{
    namespace
    {
        /// Goes through things of the open group and all that is in them, as far as it is shown.
        void visit(const Document& document, const Selection& things, const std::function<void(const Mesh&, Id face, const Transform&)>& face, const std::function<void(const Mesh&, Id edge, const Transform&)>& edge)
        {
            const Model& model = document.model();
            const std::function<void(Id, const Transform&, int)> whole = [&](Id definition, const Transform& at, int deep) {
                const Definition& d = model.definition(definition);
                for (const Id f : d.mesh.faces.ids())
                    if (!d.mesh.faces[f].look.hidden && model.isLayerVisible(d.mesh.faces[f].look.layer))
                        face(d.mesh, f, at);
                for (const Id e : d.mesh.edges.ids())
                    if (const Edge& one = d.mesh.edges[e]; !one.soft && !one.hidden && model.isLayerVisible(one.layer))
                        edge(d.mesh, e, at);
                if (deep < 40)
                    for (const Id i : d.instances.ids())
                        if (const Instance& one = d.instances[i]; !one.hidden && model.isLayerVisible(one.layer))
                            whole(one.definition, at * one.at, deep + 1);
            };
            const Definition& active = document.activeContent();
            const Transform world = document.activeTransform();
            std::set<Id> edges;
            for (const Entity& one : things)
                if (one.kind == Entity::Kind::Face)
                {
                    face(active.mesh, one.id, world);
                    for (const Id e : active.mesh.faceEdges(one.id))
                        if (!active.mesh.edges[e].soft)
                            edges.insert(e);
                }
                else if (one.kind == Entity::Kind::Edge)
                    edges.insert(one.id);
                else if (one.kind == Entity::Kind::Instance)
                    whole(active.instances[one.id].definition, world * active.instances[one.id].at, 0);
            for (const Id e : edges)
                edge(active.mesh, e, world);
        }

        Id putGroup(Document& document, const char* name, Mesh mesh, const Transform& at)
        {
            Id made = NONE;
            change(document, name, [&](Model& model) {
                Definition group;
                group.kind = Definition::Kind::Group;
                group.name = "Ground";
                group.mesh = std::move(mesh);
                Instance one;
                one.definition = model.definitions.add(std::make_shared<const Definition>(std::move(group)));
                one.at = at;
                one.layer = model.activeLayer;
                made = document.active().instances.add(one);
            });
            document.select({{Entity::Kind::Instance, made}});
            return made;
        }
    }

    std::vector<solids::Flat> facesOf(const Document& document, const Selection& things)
    {
        std::vector<solids::Flat> all;
        visit(document, things, [&](const Mesh& mesh, Id f, const Transform& at) { all.push_back(solids::flatOf(mesh, f, at)); }, [](const Mesh&, Id, const Transform&) {});
        return all;
    }

    terrain::Lines linesOf(const Document& document, const Selection& things)
    {
        terrain::Lines all;
        visit(document, things, [](const Mesh&, Id, const Transform&) {}, [&](const Mesh& mesh, Id e, const Transform& at) {
            const auto [a, b] = mesh.ends(e);
            all.emplace_back(at.point(a), at.point(b));
        });
        return all;
    }

    Id makeGrid(Document& document, const Transform& at, double width, double depth, double step)
    {
        Mesh mesh = terrain::grid(width, depth, step);
        return mesh.empty() ? NONE : putGroup(document, "From Scratch", std::move(mesh), document.activeTransform().inverse() * at);
    }

    Id makeGround(Document& document)
    {
        Mesh mesh = terrain::fromContours(linesOf(document, document.selection()));
        if (mesh.empty())
            return NONE;
        const Vec3 low = mesh.bounds().low;
        mesh.transform(Transform::translation(-low));
        return putGroup(document, "From Contours", std::move(mesh), document.activeTransform().inverse() * Transform::translation(low));
    }

    void onGround(Document& document, Ground ground, const std::function<void(Mesh&)>& what)
    {
        Transform world = document.activeTransform();
        Id definition = document.activeDefinition();
        if (ground.instance != NONE)
        {
            const Instance& one = document.activeContent().instances[ground.instance];
            world = world * one.at;
            definition = one.definition;
        }
        Mesh& mesh = document.edit(definition).mesh;
        if (world == Transform{})
        {
            what(mesh);
            return;
        }
        mesh.transform(world);
        what(mesh);
        mesh.transform(world.inverse());
    }
}
