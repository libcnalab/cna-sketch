// SPDX-License-Identifier: MIT
#include "core/Mesh.hpp"

#include <array>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>
#include <ranges>
#include <sstream>
#include <unordered_map>
#include <utility>

namespace sketch
{
    namespace
    {
        bool isOn(Vec3 a, Vec3 b, Vec3 p) { return same(lerp(a, b, nearestOnSegment(a, b, p)), p); }

        std::vector<Vec2> flatten(const PlaneFrame& frame, const std::vector<Vec3>& points)
        {
            std::vector<Vec2> flat;
            flat.reserve(points.size());
            for (const Vec3 p : points)
                flat.push_back(frame.to2D(p));
            return flat;
        }

        void eraseValue(std::vector<Id>& from, Id value) { std::erase(from, value); }

        /// Takes out points that follow themselves and ways that go there and back.
        void tidy(Loop& loop)
        {
            for (bool changed = true; changed && loop.size() >= 3;)
            {
                changed = false;
                for (std::size_t i = 0; i < loop.size() && loop.size() >= 2; ++i)
                {
                    const std::size_t n = loop.size(), next = (i + 1) % n, after = (i + 2) % n;
                    if (loop[i] == loop[next])
                    {
                        loop.erase(loop.begin() + static_cast<std::ptrdiff_t>(next));
                        changed = true;
                        break;
                    }
                    if (n >= 3 && loop[i] == loop[after])
                    {
                        const std::size_t high = std::max(next, after), low = std::min(next, after);
                        loop.erase(loop.begin() + static_cast<std::ptrdiff_t>(high));
                        loop.erase(loop.begin() + static_cast<std::ptrdiff_t>(low));
                        changed = true;
                        break;
                    }
                }
            }
        }
    }

    // ---- questions ---------------------------------------------------------------------------------

    double Mesh::edgeLength(Id edge) const
    {
        const auto [a, b] = ends(edge);
        return distance(a, b);
    }

    Id Mesh::findVertex(Vec3 p, double tolerance) const
    {
        Id found = NONE;
        double nearest = tolerance * tolerance;
        for (const Id v : vertices.ids())
        {
            const Vec3 d = vertices[v].position - p;
            if (const double square = dot(d, d); square <= nearest)
            {
                nearest = square;
                found = v;
            }
        }
        return found;
    }

    Id Mesh::findEdge(Id a, Id b) const
    {
        if (!vertices.has(a) || !vertices.has(b))
            return NONE;
        for (const Id e : vertices[a].edges)
            if (edges[e].other(a) == b)
                return e;
        return NONE;
    }

    std::vector<Vec3> Mesh::points(const Loop& loop) const
    {
        std::vector<Vec3> all;
        all.reserve(loop.size());
        for (const Id v : loop)
            all.push_back(position(v));
        return all;
    }

    std::vector<Id> Mesh::loopEdges(const Loop& loop) const
    {
        std::vector<Id> all;
        all.reserve(loop.size());
        for (std::size_t i = 0; i < loop.size(); ++i)
            if (const Id e = findEdge(loop[i], loop[(i + 1) % loop.size()]); e != NONE)
                all.push_back(e);
        return all;
    }

    std::vector<Id> Mesh::faceEdges(Id face) const
    {
        auto all = loopEdges(faces[face].outer);
        for (const auto& hole : faces[face].holes)
            for (const Id e : loopEdges(hole))
                all.push_back(e);
        return all;
    }

    double Mesh::area(Id face) const
    {
        const Face& f = faces[face];
        double sum = std::abs(dot(loopNormal(points(f.outer)), f.plane.normal));
        for (const auto& hole : f.holes)
            sum -= std::abs(dot(loopNormal(points(hole)), f.plane.normal));
        return sum / 2;
    }

    bool Mesh::faceContains(Id face, Vec3 p, bool withBorder) const
    {
        const Face& f = faces[face];
        for (const Id e : faceEdges(face))
            if (const auto [a, b] = ends(e); isOn(a, b, p))
                return withBorder;
        const PlaneFrame frame(f.plane);
        const Vec2 q = frame.to2D(p);
        if (!isInside(flatten(frame, points(f.outer)), q))
            return false;
        return std::ranges::none_of(f.holes, [&](const Loop& hole) { return isInside(flatten(frame, points(hole)), q); });
    }

    std::vector<Id> Mesh::triangleVertices(Id face) const
    {
        const Face& f = faces[face];
        const PlaneFrame frame(f.plane);
        std::vector<Id> corners = f.outer;
        std::vector<std::vector<Vec2>> holes;
        for (const auto& hole : f.holes)
        {
            corners.insert(corners.end(), hole.begin(), hole.end());
            holes.push_back(flatten(frame, points(hole)));
        }
        std::vector<Id> result;
        for (const int i : triangulate(flatten(frame, points(f.outer)), holes))
            result.push_back(corners[static_cast<std::size_t>(i)]);
        return result;
    }

    std::vector<Vec3> Mesh::triangles(Id face) const { return points(triangleVertices(face)); }

    Box Mesh::bounds() const
    {
        Box box;
        for (const Id v : vertices.ids())
            box.add(vertices[v].position);
        return box;
    }

    Box Mesh::faceBounds(Id face) const
    {
        Box box;
        for (const Id v : faces[face].outer)
            box.add(position(v));
        return box;
    }

    void Mesh::connected(std::set<Id>& someEdges, std::set<Id>& someFaces) const
    {
        std::vector<Id> open;
        std::set<Id> seen;
        const auto reach = [&](Id v) {
            if (seen.insert(v).second)
                open.push_back(v);
        };
        for (const Id e : someEdges)
        {
            reach(edges[e].a);
            reach(edges[e].b);
        }
        for (const Id f : someFaces)
        {
            std::ranges::for_each(faces[f].outer, reach);
            for (const auto& hole : faces[f].holes)
                std::ranges::for_each(hole, reach);
        }
        while (!open.empty())
        {
            const Id v = open.back();
            open.pop_back();
            for (const Id e : vertices[v].edges)
            {
                someEdges.insert(e);
                reach(edges[e].other(v));
                for (const Id f : edges[e].faces)
                    if (someFaces.insert(f).second)
                    {
                        for (const Id w : faces[f].outer)
                            reach(w);
                        for (const auto& hole : faces[f].holes)
                            for (const Id w : hole)
                                reach(w);
                    }
            }
        }
    }

    bool Mesh::isSolid() const
    {
        if (faces.empty())
            return false;
        for (const Id e : edges.ids())
            if (edges[e].faces.size() != 2)
                return false;
        return true;
    }

    std::vector<Mesh::Part> Mesh::parts() const
    {
        // The faces may be turned either way, so they are turned alike first.
        Mesh turned = *this;
        std::vector<Part> parts;
        std::vector<std::vector<Vec3>> corners;
        std::set<Id> done;
        for (const Id start : faces.ids())
        {
            if (done.contains(start))
                continue;
            turned.orientLike(start);
            std::set<Id> around;
            Part part{{start}, 0, 0};
            turned.connected(around, part.faces);
            auto& all = corners.emplace_back();
            const Vec3 origin = position(faces[start].outer[0]);
            for (const Id f : part.faces)
            {
                done.insert(f);
                const auto some = turned.triangles(f);
                for (std::size_t i = 0; i + 2 < some.size(); i += 3)
                    part.volume += dot(some[i] - origin, cross(some[i + 1] - origin, some[i + 2] - origin)) / 6;
                all.insert(all.end(), some.begin(), some.end());
            }
            part.volume = std::abs(part.volume);
            parts.push_back(std::move(part));
        }
        for (std::size_t inner = 0; inner < parts.size(); ++inner)
        {
            const Vec3 p = position(faces[*parts[inner].faces.begin()].outer[0]);
            for (std::size_t outer = 0; outer < parts.size(); ++outer)
            {
                if (outer == inner || parts[outer].volume <= parts[inner].volume)
                    continue;
                // From inside, the triangles fill the whole view, from outside they cancel out.
                double angle = 0;
                for (std::size_t i = 0; i + 2 < corners[outer].size(); i += 3)
                {
                    const Vec3 a = corners[outer][i] - p, b = corners[outer][i + 1] - p, c = corners[outer][i + 2] - p;
                    const double x = length(a), y = length(b), z = length(c);
                    angle += 2 * std::atan2(dot(a, cross(b, c)), x * y * z + dot(a, b) * z + dot(b, c) * x + dot(c, a) * y);
                }
                if (std::abs(angle) > 3 * std::numbers::pi)
                    ++parts[inner].depth;
            }
        }
        return parts;
    }

    double Mesh::volume() const
    {
        double sum = 0;
        if (isSolid())
            for (const Part& part : parts())
                sum += part.depth % 2 == 0 ? part.volume : -part.volume; // a hollow, or something in a hollow
        return sum;
    }

    // ---- the low level -----------------------------------------------------------------------------

    Id Mesh::addVertex(Vec3 p) { return vertices.add({p, {}}); }

    Id Mesh::addEdge(Id a, Id b)
    {
        if (a == b)
            return NONE;
        if (const Id found = findEdge(a, b); found != NONE)
            return found;
        Edge edge;
        edge.a = a;
        edge.b = b;
        const Id e = edges.add(std::move(edge));
        vertices[a].edges.push_back(e);
        vertices[b].edges.push_back(e);
        return e;
    }

    Id Mesh::addFace(Loop outer, std::vector<Loop> holes, const FaceLook& look)
    {
        tidy(outer);
        if (outer.size() < 3)
            return NONE;
        for (auto& hole : holes)
            tidy(hole);
        std::erase_if(holes, [](const Loop& hole) { return hole.size() < 3; });
        const auto corners = points(outer);
        const Vec3 normal = loopNormal(corners);
        if (length(normal) <= TOLERANCE * TOLERANCE)
            return NONE;
        Vec3 middle;
        for (const Vec3 p : corners)
            middle += p / static_cast<double>(corners.size());
        const Id f = faces.add({Plane::through(middle, normal), std::move(outer), std::move(holes), look});
        const auto link = [&](const Loop& loop) {
            for (std::size_t i = 0; i < loop.size(); ++i)
            {
                auto& of = edges[addEdge(loop[i], loop[(i + 1) % loop.size()])].faces;
                if (std::ranges::find(of, f) == of.end())
                    of.push_back(f);
            }
        };
        link(faces[f].outer);
        for (const auto& hole : faces[f].holes)
            link(hole);
        return f;
    }

    void Mesh::removeFace(Id face)
    {
        if (!faces.has(face))
            return;
        for (const Id e : faceEdges(face))
            eraseValue(edges[e].faces, face);
        faces.remove(face);
    }

    void Mesh::unlinkEdge(Id edge)
    {
        const Edge gone = edges[edge];
        eraseValue(vertices[gone.a].edges, edge);
        eraseValue(vertices[gone.b].edges, edge);
        edges.remove(edge);
        dropLooseVertex(gone.a);
        dropLooseVertex(gone.b);
    }

    void Mesh::removeEdge(Id edge)
    {
        if (!edges.has(edge))
            return;
        for (const Id f : std::vector<Id>(edges[edge].faces))
            removeFace(f);
        unlinkEdge(edge);
    }

    void Mesh::dropLooseVertex(Id vertex)
    {
        if (vertices.has(vertex) && vertices[vertex].edges.empty())
            vertices.remove(vertex);
    }

    Id Mesh::splitEdge(Id edge, Vec3 at)
    {
        const Edge whole = edges[edge];
        if (same(at, position(whole.a)))
            return whole.a;
        if (same(at, position(whole.b)))
            return whole.b;
        const Id middle = addVertex(at);
        // The old edge keeps the first half.
        eraseValue(vertices[whole.b].edges, edge);
        edges[edge].b = middle;
        vertices[middle].edges.push_back(edge);
        Edge rest = whole;
        rest.a = middle;
        const Id second = edges.add(std::move(rest));
        vertices[middle].edges.push_back(second);
        vertices[whole.b].edges.push_back(second);
        const auto pass = [&](Loop& loop) {
            for (std::size_t i = 0; i < loop.size(); ++i)
            {
                const Id from = loop[i], to = loop[(i + 1) % loop.size()];
                if ((from == whole.a && to == whole.b) || (from == whole.b && to == whole.a))
                {
                    loop.insert(loop.begin() + static_cast<std::ptrdiff_t>(i) + 1, middle);
                    ++i;
                }
            }
        };
        for (const Id f : whole.faces)
        {
            pass(faces[f].outer);
            for (auto& hole : faces[f].holes)
                pass(hole);
        }
        return middle;
    }

    bool Mesh::heal(Id vertex)
    {
        if (!vertices.has(vertex) || vertices[vertex].edges.size() != 2)
            return false;
        const Id first = vertices[vertex].edges[0], second = vertices[vertex].edges[1];
        const Edge one = edges[first], two = edges[second];
        const Id a = one.other(vertex), b = two.other(vertex);
        if (a == b || findEdge(a, b) != NONE || one.curve != NONE || two.curve != NONE || one.layer != two.layer || one.material != two.material || one.soft != two.soft ||
            one.smooth != two.smooth || one.hidden != two.hidden)
            return false;
        if (!isOn(position(a), position(b), position(vertex)) || dot(position(a) - position(vertex), position(b) - position(vertex)) >= 0)
            return false;
        auto here = one.faces, there = two.faces;
        std::ranges::sort(here);
        std::ranges::sort(there);
        if (here != there)
            return false;
        for (const Id f : here)
            if (faces[f].outer.size() <= 3 && std::ranges::find(faces[f].outer, vertex) != faces[f].outer.end())
                return false;
        for (const Id f : here)
        {
            eraseValue(faces[f].outer, vertex);
            for (auto& hole : faces[f].holes)
                eraseValue(hole, vertex);
        }
        eraseValue(vertices[b].edges, second);
        vertices[b].edges.push_back(first);
        edges[first].a = a;
        edges[first].b = b;
        edges.remove(second);
        vertices.remove(vertex);
        return true;
    }

    TexturePins pinsOf(const Plane& plane, const std::optional<Placement>& placement, bool back)
    {
        const PlaneFrame frame(plane);
        const auto m = placement.value_or(Placement{}).m;
        const double d = m[0] * m[4] - m[1] * m[3];
        const auto at = [&](double x, double y) {
            x = (back ? -x : x) - m[2];
            y -= m[5];
            return frame.origin + frame.u * ((m[4] * x - m[1] * y) / d) + frame.v * ((m[0] * y - m[3] * x) / d);
        };
        return {at(0, 0), at(1000, 0), at(0, 1000)};
    }

    std::optional<Placement> placementOf(const Plane& plane, const TexturePins& pins, bool back)
    {
        const PlaneFrame frame(plane);
        const Vec2 o = frame.to2D(pins.origin), b = frame.to2D(pins.right) - o, c = frame.to2D(pins.up) - o;
        const double d = b.x * c.y - b.y * c.x;
        if (std::abs(d) < 1e-9)
            return std::nullopt;
        const double x = (back ? -1000 : 1000) / d, y = 1000 / d;
        Placement one;
        one.m = {c.y * x, -c.x * x, 0, -b.y * y, b.x * y, 0, 0, 0, 1};
        one.m[2] = -(one.m[0] * o.x + one.m[1] * o.y);
        one.m[5] = -(one.m[3] * o.x + one.m[4] * o.y);
        return one;
    }

    Placement Mesh::shownPlacement(const Face& face, bool back) const
    {
        const auto& placement = back ? face.look.backPlacement : face.look.frontPlacement;
        if (!placement || !placement->isBent())
            return placement.value_or(Placement{});
        // The face may have grown over the horizon since.
        const PlaneFrame frame(face.plane);
        double least = INFINITY, most = 0;
        Vec2 middle{};
        for (const Id v : face.outer)
        {
            const Vec2 p = onPlane(frame, position(v));
            const double depth = placement->raw(p).z;
            least = std::min(least, depth);
            most = std::max(most, depth);
            middle = middle + p * (1.0 / static_cast<double>(face.outer.size()));
        }
        if (least > most * 1e-3)
            return *placement;
        return placement->raw(middle).z > most * 1e-3 ? placement->straight(middle) : Placement{};
    }

    namespace
    {
        /// Textures that were put somewhere on a face go with it.
        template <typename Move>
        void carryTextures(Face& face, const Plane& before, const Move& move)
        {
            const PlaneFrame was(before), is(face.plane);
            const auto to = [&](Vec2 p) { return onPlane(is, move(was.to3D(p))); };
            for (auto* placement : {&face.look.frontPlacement, &face.look.backPlacement})
                if (*placement)
                    if (const auto moved = (*placement)->movedBy({to({0, 0}), to({1000, 0}), to({0, 1000})}))
                        *placement = moved;
        }
    }

    void Mesh::reverse(Id face)
    {
        Face& f = faces[face];
        const PlaneFrame was(f.plane), is(f.plane.flipped());
        const auto turned = [&](const std::optional<Placement>& placement) -> std::optional<Placement> {
            const auto from = [&](Vec2 p) { return onPlane(was, is.to3D(p)); };
            return placement ? std::optional(placement->after({from({0, 0}), from({1000, 0}), from({0, 1000})}).mirrored()) : std::nullopt;
        };
        const auto front = turned(f.look.frontPlacement), back = turned(f.look.backPlacement);
        f.plane = f.plane.flipped();
        std::ranges::reverse(f.outer);
        for (auto& hole : f.holes)
            std::ranges::reverse(hole);
        std::swap(f.look.front, f.look.back);
        f.look.frontPlacement = back;
        f.look.backPlacement = front;
    }

    namespace
    {
        /// Whether the loop goes from a to b (1), from b to a (-1) or neither (0).
        int directionIn(const Loop& loop, Id a, Id b)
        {
            for (std::size_t i = 0; i < loop.size(); ++i)
            {
                const Id from = loop[i], to = loop[(i + 1) % loop.size()];
                if (from == a && to == b)
                    return 1;
                if (from == b && to == a)
                    return -1;
            }
            return 0;
        }
        int directionIn(const Face& face, Id a, Id b)
        {
            if (const int d = directionIn(face.outer, a, b); d != 0)
                return d;
            for (const auto& hole : face.holes)
                if (const int d = directionIn(hole, a, b); d != 0)
                    return d;
            return 0;
        }
    }

    void Mesh::orientLike(Id face)
    {
        std::vector<Id> open{face};
        std::unordered_set<Id> done{face};
        while (!open.empty())
        {
            const Id f = open.back();
            open.pop_back();
            for (const Id e : faceEdges(f))
            {
                const Edge& edge = edges[e];
                if (edge.faces.size() != 2)
                    continue;
                const Id g = edge.faces[0] == f ? edge.faces[1] : edge.faces[0];
                if (!done.insert(g).second)
                    continue;
                // Neighbours that face the same way run along their common edge in opposite directions.
                if (directionIn(faces[f], edge.a, edge.b) == directionIn(faces[g], edge.a, edge.b))
                    reverse(g);
                open.push_back(g);
            }
        }
    }

    // ---- drawing -----------------------------------------------------------------------------------

    /// Finds the edges and vertices near a place without looking at all of them.
    struct Mesh::Index
    {
        explicit Index(const Mesh& of) : mesh(of)
        {
            double sum = 0;
            for (const Id e : mesh.edges.ids())
                sum += mesh.edgeLength(e);
            cell = std::max(1.0, mesh.edges.empty() ? 1000.0 : 2 * sum / static_cast<double>(mesh.edges.size()));
            for (const Id v : mesh.vertices.ids())
                addVertex(v);
            for (const Id e : mesh.edges.ids())
                addEdge(e);
        }
        void addVertex(Id v)
        {
            Box box;
            box.add(mesh.position(v));
            (void)eachCell(box, [&](std::uint64_t key) { vertices[key].push_back(v); });
        }
        void addEdge(Id e)
        {
            const auto [a, b] = mesh.ends(e);
            Box box;
            box.add(a);
            box.add(b);
            if (!eachCell(box, [&](std::uint64_t key) { edges[key].push_back(e); }))
                longOnes.push_back(e);
        }
        /// After a vertex has been made or joined with another one.
        void changed(Id v)
        {
            addVertex(v);
            for (const Id e : mesh.vertices[v].edges)
                addEdge(e);
        }
        /// In the order of their numbers; more than those that are really there, but none is missing.
        [[nodiscard]] std::vector<Id> verticesNear(const Box& box) const
        {
            std::vector<Id> found;
            if (!eachCell(box, [&](std::uint64_t key) { take(vertices, key, found); }))
                return mesh.vertices.ids().list();
            return tidied(std::move(found), mesh.vertices);
        }
        [[nodiscard]] std::vector<Id> edgesNear(const Box& box) const
        {
            std::vector<Id> found = longOnes;
            if (!eachCell(box, [&](std::uint64_t key) { take(edges, key, found); }))
                return mesh.edges.ids().list();
            return tidied(std::move(found), mesh.edges);
        }

    private:
        using Cells = std::unordered_map<std::uint64_t, std::vector<Id>>;
        static void take(const Cells& cells, std::uint64_t key, std::vector<Id>& found)
        {
            if (const auto here = cells.find(key); here != cells.end())
                found.insert(found.end(), here->second.begin(), here->second.end());
        }
        template <typename T>
        static std::vector<Id> tidied(std::vector<Id> found, const Slots<T>& all)
        {
            std::ranges::sort(found);
            found.erase(std::ranges::unique(found).begin(), found.end());
            std::erase_if(found, [&](Id id) { return !all.has(id); });
            return found;
        }
        /// @return false if there are too many of them
        template <typename F>
        [[nodiscard]] bool eachCell(const Box& box, const F& visit) const
        {
            const auto first = [&](double low) { return static_cast<std::int64_t>(std::floor((low - 2 * TOLERANCE) / cell)); };
            const auto last = [&](double high) { return static_cast<std::int64_t>(std::floor((high + 2 * TOLERANCE) / cell)); };
            const double many = (box.size().x / cell + 2) * (box.size().y / cell + 2) * (box.size().z / cell + 2);
            if (!(many < 200))
                return false;
            for (auto x = first(box.low.x); x <= last(box.high.x); ++x)
                for (auto y = first(box.low.y); y <= last(box.high.y); ++y)
                    for (auto z = first(box.low.z); z <= last(box.high.z); ++z)
                        // Cells that share a number only cost a look at too many.
                        visit((static_cast<std::uint64_t>(x) * 73856093U) ^ (static_cast<std::uint64_t>(y) * 19349663U) ^ (static_cast<std::uint64_t>(z) * 83492791U));
            return true;
        }

        const Mesh& mesh;
        double cell = 1;
        Cells vertices, edges;
        std::vector<Id> longOnes;
    };

    template <typename F>
    void Mesh::eachVertexNear(const Box& box, const Index* index, const F& visit) const
    {
        if (index != nullptr)
            std::ranges::for_each(index->verticesNear(box), visit);
        else
            for (const Id v : vertices.ids())
                visit(v);
    }

    template <typename F>
    void Mesh::eachEdgeNear(const Box& box, const Index* index, const F& visit) const
    {
        if (index != nullptr)
            std::ranges::for_each(index->edgesNear(box), visit);
        else
            for (const Id e : edges.ids())
                visit(e);
    }

    Id Mesh::vertexAt(Vec3 p, Index* index)
    {
        Box here;
        here.add(p);
        Id found = NONE;
        double nearest = TOLERANCE * TOLERANCE;
        eachVertexNear(here, index, [&](Id v) {
            const Vec3 d = position(v) - p;
            if (const double square = dot(d, d); square <= nearest)
            {
                nearest = square;
                found = v;
            }
        });
        if (found != NONE)
            return found;
        Id on = NONE;
        eachEdgeNear(here, index, [&](Id e) {
            if (on == NONE)
                if (const auto [a, b] = ends(e); isOn(a, b, p))
                    on = e;
        });
        if (on == NONE)
        {
            const Id made = addVertex(p);
            if (index != nullptr)
                index->addVertex(made);
            return made;
        }
        const auto [a, b] = ends(on);
        return splitAndJoin(on, lerp(a, b, nearestOnSegment(a, b, p)), index);
    }

    Id Mesh::splitAndJoin(Id edge, Vec3 at, Index* index)
    {
        const Id v = joinWithNear(splitEdge(edge, at), index);
        if (index != nullptr)
            index->changed(v);
        return v;
    }

    std::vector<Id> Mesh::edgesAlong(Vec3 from, Vec3 to, const Index* index) const
    {
        std::vector<Id> along;
        Box box;
        box.add(from);
        box.add(to);
        eachEdgeNear(box, index, [&](Id e) {
            const auto [a, b] = ends(e);
            Box other;
            other.add(a);
            other.add(b);
            if (box.overlaps(other) && isOn(from, to, a) && isOn(from, to, b))
                along.push_back(e);
        });
        return along;
    }

    std::vector<Id> Mesh::insertSegment(Vec3 from, Vec3 to, const Drawing& drawing, Index* index)
    {
        const Id first = vertexAt(from, index), last = vertexAt(to, index);
        std::vector<Id> made;
        if (first == last)
        {
            dropLooseVertex(first);
            return made;
        }
        const Vec3 a = position(first), b = position(last);
        Box box;
        box.add(a);
        box.add(b);
        // Edges that it crosses get a vertex there.
        std::vector<std::pair<Id, Vec3>> crossings;
        eachEdgeNear(box, index, [&](Id e) {
            const auto [c, d] = ends(e);
            Box other;
            other.add(c);
            other.add(d);
            if (!box.overlaps(other))
                return;
            const auto near = nearestOfLines(a, b - a, c, d - c);
            if (!near || near->first <= 0 || near->first >= 1 || near->second <= 0 || near->second >= 1)
                return;
            const Vec3 p = lerp(c, d, near->second);
            if (same(p, lerp(a, b, near->first)) && !same(p, c) && !same(p, d) && !same(p, a) && !same(p, b))
                crossings.emplace_back(e, p);
        });
        // Where several cross at the same place there is only one.
        for (const auto& [e, p] : crossings)
            if (edges.has(e))
                (void)splitAndJoin(e, p, index);
        // Every vertex on the way is a stop.
        std::vector<std::pair<double, Id>> stops;
        eachVertexNear(box, index, [&](Id v) {
            const Vec3 p = position(v);
            if (v == first || v == last)
                return;
            const double t = nearestOnSegment(a, b, p);
            if (t > 0 && t < 1 && same(lerp(a, b, t), p))
                stops.emplace_back(t, v);
        });
        std::ranges::sort(stops);
        stops.insert(stops.begin(), {0.0, first});
        stops.emplace_back(1.0, last);
        for (std::size_t i = 0; i + 1 < stops.size(); ++i)
        {
            if (const Id there = findEdge(stops[i].second, stops[i + 1].second); there != NONE)
            {
                made.push_back(there);
                continue;
            }
            const Id e = addEdge(stops[i].second, stops[i + 1].second);
            if (e == NONE)
                continue;
            edges[e].curve = drawing.curve;
            edges[e].layer = drawing.layer;
            edges[e].soft = drawing.soft;
            edges[e].smooth = drawing.smooth;
            made.push_back(e);
            if (index != nullptr)
                index->addEdge(e);
        }
        return made;
    }

    Mesh::Change Mesh::addPath(std::span<const Vec3> path, bool closed, const Drawing& drawing)
    {
        const std::size_t count = path.size() < 2 ? 0 : closed && path.size() > 2 ? path.size() : path.size() - 1;
        std::vector<std::pair<Vec3, Vec3>> lines;
        for (std::size_t i = 0; i < count; ++i)
            lines.emplace_back(path[i], path[(i + 1) % path.size()]);
        return addLines(lines, drawing);
    }

    Mesh::Change Mesh::addLines(std::span<const std::pair<Vec3, Vec3>> lines, const Drawing& drawing)
    {
        Change change;
        std::optional<Index> some;
        if (lines.size() > 8)
            some.emplace(*this);
        Index* const index = some ? &*some : nullptr;
        for (const auto& [a, b] : lines)
            insertSegment(a, b, drawing, index);
        // A later part may have split an earlier one, so they are looked for only now.
        std::set<Id> along;
        for (const auto& [a, b] : lines)
            for (const Id e : edgesAlong(a, b, index))
                along.insert(e);
        change.edges.assign(along.begin(), along.end());
        change.faces = findFaces(change.edges, drawing);
        return change;
    }

    std::vector<Id> Mesh::findFaces(const std::vector<Id>& along, const Drawing& drawing)
    {
        std::vector<Plane> planes;
        const auto propose = [&](const Plane& plane, Vec3 a, Vec3 b) {
            if (std::ranges::none_of(planes, [&](const Plane& p) { return p.coincides(plane, a) && p.contains(b); }))
                planes.push_back(plane);
        };
        for (const Id e : along)
        {
            if (!edges.has(e))
                continue;
            const auto [a, b] = ends(e);
            for (const Id f : faces.ids())
                if (faces[f].plane.contains(a) && faces[f].plane.contains(b))
                    propose(faces[f].plane, a, b);
        }
        if (drawing.makeFaces)
            for (const Id e : along)
            {
                if (!edges.has(e))
                    continue;
                const auto [a, b] = ends(e);
                const Vec3 direction = b - a;
                // The first edges on either side that turn away; what goes straight on tells no plane.
                std::unordered_set<Id> seen{e};
                std::vector<Id> open{edges[e].a, edges[e].b};
                while (!open.empty())
                {
                    const Id v = open.back();
                    open.pop_back();
                    for (const Id other : vertices[v].edges)
                    {
                        if (!seen.insert(other).second)
                            continue;
                        const Id w = edges[other].other(v);
                        const Vec3 away = position(w) - position(v);
                        if (parallel(direction, away, 1e-5))
                            open.push_back(w);
                        else
                            propose(Plane::through(a, cross(direction, away)), a, b);
                    }
                }
            }
        std::vector<Id> found;
        for (const Plane& plane : planes)
        {
            std::unordered_set<Id> seeds;
            for (const Id e : along)
                if (edges.has(e))
                    if (const auto [a, b] = ends(e); plane.contains(a) && plane.contains(b))
                        seeds.insert(e);
            for (const Id f : rebuildPlane(plane, {}, seeds, drawing))
                found.push_back(f);
        }
        std::erase_if(found, [&](Id f) { return !faces.has(f); });
        return found;
    }

    // ---- the pieces of a plane ---------------------------------------------------------------------

    struct Mesh::Cell
    {
        Loop outer;
        std::vector<Loop> holes;
        std::vector<Vec2> outline;
        std::vector<std::vector<Vec2>> gaps;
        double area = 0;
    };

    Mesh::Region Mesh::regionOf(Id face) const
    {
        const Face& f = faces[face];
        Region region{{points(f.outer)}, f.look, f.plane.normal, Region::Mode::Fill};
        for (const auto& hole : f.holes)
            region.loops.push_back(points(hole));
        return region;
    }

    std::vector<Mesh::Cell> Mesh::cellsOf(const Plane& plane, const PlaneFrame& frame) const
    {
        // The edges in the plane as a graph; ways are half edges: 2i from a to b, 2i + 1 back.
        std::vector<char> inPlane(vertices.bound(), 0);
        for (const Id v : vertices.ids())
            inPlane[v] = plane.contains(position(v)) ? 1 : 0;
        struct Link
        {
            Id a, b;
        };
        std::vector<Link> links;
        for (const Id e : edges.ids())
            if (inPlane[edges[e].a] != 0 && inPlane[edges[e].b] != 0)
                links.push_back({edges[e].a, edges[e].b});
        std::vector<Cell> cells;
        std::vector<std::vector<std::size_t>> cycles;
        std::vector<std::vector<Vec2>> outlines;
        std::vector<double> areas;
        const auto start = [&](std::size_t way) { return way % 2 == 0 ? links[way / 2].a : links[way / 2].b; };
        const auto end = [&](std::size_t way) { return way % 2 == 0 ? links[way / 2].b : links[way / 2].a; };
        // Once to find the edges that have the same piece on both sides, which bound nothing, and once without them.
        for (int round = 0; round < 2; ++round)
        {
            cycles.clear();
            std::unordered_map<Id, std::vector<std::pair<double, std::size_t>>> out;
            for (std::size_t way = 0; way < 2 * links.size(); ++way)
            {
                const Vec2 d = frame.to2D(position(end(way))) - frame.to2D(position(start(way)));
                out[start(way)].emplace_back(std::atan2(d.y, d.x), way);
            }
            std::vector<std::size_t> placeOf(2 * links.size());
            for (auto& [v, ways] : out)
            {
                std::ranges::sort(ways);
                for (std::size_t i = 0; i < ways.size(); ++i)
                    placeOf[ways[i].second] = i;
            }
            std::vector<std::size_t> cycleOf(2 * links.size(), static_cast<std::size_t>(-1));
            for (std::size_t first = 0; first < 2 * links.size(); ++first)
            {
                if (cycleOf[first] != static_cast<std::size_t>(-1))
                    continue;
                std::vector<std::size_t> cycle;
                for (std::size_t way = first; cycleOf[way] == static_cast<std::size_t>(-1);)
                {
                    cycleOf[way] = cycles.size();
                    cycle.push_back(way);
                    // At its end the next way to the right of the way back keeps the piece on the left.
                    const auto& ways = out[end(way)];
                    const std::size_t back = placeOf[way ^ 1U];
                    way = ways[(back + ways.size() - 1) % ways.size()].second;
                }
                cycles.push_back(std::move(cycle));
            }
            if (round == 1)
                break;
            std::vector<Link> kept;
            for (std::size_t i = 0; i < links.size(); ++i)
                if (cycleOf[2 * i] != cycleOf[2 * i + 1])
                    kept.push_back(links[i]);
            if (kept.size() == links.size())
                break;
            links = std::move(kept);
        }
        std::vector<Loop> borders;
        for (const auto& cycle : cycles)
        {
            Loop loop;
            std::vector<Vec2> outline;
            for (const std::size_t way : cycle)
            {
                loop.push_back(start(way));
                outline.push_back(frame.to2D(position(start(way))));
            }
            areas.push_back(doubleArea(outline) / 2);
            outlines.push_back(std::move(outline));
            borders.push_back(std::move(loop));
        }
        std::vector<std::size_t> cellOf(cycles.size(), static_cast<std::size_t>(-1));
        for (std::size_t i = 0; i < cycles.size(); ++i)
            if (areas[i] > TOLERANCE * TOLERANCE)
            {
                cellOf[i] = cells.size();
                cells.push_back({borders[i], {}, outlines[i], {}, areas[i]});
            }
        // The outside of each part that hangs together is a hole of the smallest piece around it.
        std::vector<const std::vector<Vec2>*> pieces;
        for (const Cell& cell : cells)
            pieces.push_back(&cell.outline);
        const OutlineFinder finder(pieces);
        for (std::size_t i = 0; i < cycles.size(); ++i)
        {
            if (areas[i] >= -TOLERANCE * TOLERANCE)
                continue;
            const std::unordered_set<Id> own(borders[i].begin(), borders[i].end());
            Cell* around = nullptr;
            for (const std::size_t c : finder.around(outlines[i][0]))
            {
                Cell& cell = cells[c];
                if (cell.area <= -areas[i] || (around != nullptr && cell.area >= around->area))
                    continue;
                if (std::ranges::any_of(cell.outer, [&](Id v) { return own.contains(v); }))
                    continue;
                if (isInside(cell.outline, outlines[i][0]))
                    around = &cell;
            }
            if (around != nullptr)
            {
                around->holes.push_back(borders[i]);
                around->gaps.push_back(outlines[i]);
            }
        }
        return cells;
    }

    std::vector<Id> Mesh::rebuildPlane(const Plane& plane, const std::vector<Region>& regions, const std::unordered_set<Id>& seeds, const Drawing& drawing)
    {
        const PlaneFrame frame(plane);
        struct Old
        {
            Id id;
            std::vector<std::vector<Vec2>> loops;
            double area;
            std::vector<std::size_t> pieces;
        };
        std::vector<Old> old;
        for (const Id f : faces.ids())
        {
            const Face& face = faces[f];
            if (!parallel(face.plane.normal, plane.normal, 1e-4) || !std::ranges::all_of(face.outer, [&](Id v) { return plane.contains(position(v)); }))
                continue;
            Old entry{f, {flatten(frame, points(face.outer))}, area(f), {}};
            for (const auto& hole : face.holes)
                entry.loops.push_back(flatten(frame, points(hole)));
            old.push_back(std::move(entry));
        }
        // Where two lie over each other the smaller one counts.
        std::ranges::sort(old, {}, &Old::area);
        std::vector<std::vector<std::vector<Vec2>>> shapes;
        for (const auto& region : regions)
        {
            auto& shape = shapes.emplace_back();
            for (const auto& loop : region.loops)
                shape.push_back(flatten(frame, loop));
        }
        const auto covers = [](const std::vector<std::vector<Vec2>>& loops, Vec2 p) {
            bool inside = false;
            for (const auto& loop : loops)
                inside = inside != isInside(loop, p);
            return inside;
        };
        const auto cells = cellsOf(plane, frame);
        struct Wanted
        {
            std::size_t cell;
            FaceLook look;
            std::optional<Vec3> normal; ///< none: a new face, turned by its neighbours
            Id was = NONE;
        };
        std::vector<Wanted> wanted;
        std::vector<const std::vector<Vec2>*> outlines;
        for (const Old& entry : old)
            outlines.push_back(&entry.loops[0]);
        const OutlineFinder finder(outlines);
        std::vector<const std::vector<Vec2>*> borders;
        for (const auto& shape : shapes)
            borders.push_back(&shape.front());
        const OutlineFinder shapeFinder(borders);
        for (std::size_t c = 0; c < cells.size(); ++c)
        {
            const Cell& cell = cells[c];
            const auto sample = pointInside(cell.outline, cell.gaps);
            if (!sample)
                continue;
            Old* before = nullptr;
            for (const std::size_t o : finder.around(*sample))
                if (Old& entry = old[o]; covers(entry.loops, *sample))
                {
                    if (before == nullptr)
                        before = &entry;
                    entry.pieces.push_back(c);
                }
            const Region *fill = nullptr, *toggle = nullptr;
            bool toggled = false;
            for (const std::size_t r : shapeFinder.around(*sample))
                if (covers(shapes[r], *sample))
                {
                    if (regions[r].mode == Region::Mode::Fill)
                        fill = &regions[r];
                    else
                    {
                        toggle = &regions[r];
                        toggled = !toggled;
                    }
                }
            if (before != nullptr && !toggled)
                wanted.push_back({c, faces[before->id].look, faces[before->id].plane.normal, before->id});
            else if (before == nullptr && (toggled || fill != nullptr))
            {
                const Region& region = toggled ? *toggle : *fill;
                wanted.push_back({c, region.look, region.normal, NONE});
            }
            else if (before == nullptr && drawing.makeFaces)
            {
                bool closed = false;
                for (const Id e : loopEdges(cell.outer))
                    closed = closed || seeds.contains(e);
                if (closed)
                {
                    FaceLook look;
                    look.layer = drawing.layer;
                    wanted.push_back({c, look, std::nullopt, NONE});
                }
            }
        }
        // Faces that stay as they are keep their identity.
        std::unordered_set<Id> kept;
        for (const auto& entry : old)
        {
            if (entry.pieces.empty())
            {
                kept.insert(entry.id); // its own edges do not enclose it: nothing here can tell anything about it
                continue;
            }
            if (entry.pieces.size() != 1)
                continue;
            const Cell& cell = cells[entry.pieces[0]];
            const auto at = std::ranges::lower_bound(wanted, entry.pieces[0], {}, &Wanted::cell); // they are in the order of the cells
            const bool stays = at != wanted.end() && at->cell == entry.pieces[0] && at->was == entry.id;
            if (!stays)
                continue;
            auto now = faceEdges(entry.id), then = loopEdges(cell.outer);
            for (const auto& hole : cell.holes)
                for (const Id e : loopEdges(hole))
                    then.push_back(e);
            std::ranges::sort(now);
            std::ranges::sort(then);
            if (now == then)
                kept.insert(entry.id);
        }
        for (const auto& entry : old)
            if (!kept.contains(entry.id))
                removeFace(entry.id);
        std::vector<Id> made;
        for (const auto& want : wanted)
        {
            if (want.was != NONE && kept.contains(want.was))
                continue;
            const Id f = addFace(cells[want.cell].outer, cells[want.cell].holes, want.look);
            if (f == NONE)
                continue;
            faces[f].plane = plane; // all pieces of a plane have exactly the same one
            if (want.normal)
            {
                if (dot(plane.normal, *want.normal) < 0)
                {
                    reverse(f);
                    // The look was given for the side that the normal shows already.
                    faces[f].look = want.look;
                }
            }
            else
                orientNew(f, drawing);
            made.push_back(f);
        }
        return made;
    }

    void Mesh::orientNew(Id face, const Drawing& drawing)
    {
        int votes = 0;
        for (const Id e : faceEdges(face))
        {
            const Edge& edge = edges[e];
            if (edge.faces.size() != 2)
                continue;
            const Id other = edge.faces[0] == face ? edge.faces[1] : edge.faces[0];
            votes += directionIn(faces[face], edge.a, edge.b) == directionIn(faces[other], edge.a, edge.b) ? -1 : 1;
        }
        const Plane plane = faces[face].plane;
        bool turn = votes < 0;
        if (votes == 0)
        {
            if (std::abs(plane.normal.z) > 1 - 1e-9 && std::abs(plane.offset) <= TOLERANCE)
                turn = plane.normal.z > 0;
            else if (drawing.viewDirection)
                turn = dot(plane.normal, *drawing.viewDirection) > 0;
        }
        if (turn)
            reverse(face);
    }

    // ---- erasing -----------------------------------------------------------------------------------

    void Mesh::erase(const std::vector<Id>& someEdges, const std::vector<Id>& someFaces)
    {
        for (const Id f : someFaces)
            removeFace(f);
        std::vector<Id> gone;
        for (const Id e : std::set<Id>(someEdges.begin(), someEdges.end()))
            if (edges.has(e))
                gone.push_back(e);
        // Faces on both sides of a vanishing edge share their fate.
        std::map<Id, Id> parent;
        const std::function<Id(Id)> root = [&](Id f) -> Id {
            const Id p = parent.try_emplace(f, f).first->second;
            return p == f ? f : parent[f] = root(p);
        };
        std::set<Id> doomed;
        std::map<Id, std::vector<std::size_t>> filled; // holes that go
        for (const Id e : gone)
        {
            const auto& around = edges[e].faces;
            const auto [a, b] = ends(e);
            if (around.size() == 2 && faces[around[0]].plane.coincides(faces[around[1]].plane, a) && faces[around[1]].plane.contains(b))
                parent[root(around[0])] = root(around[1]);
            else if (around.size() == 1 && directionIn(faces[around[0]].outer, edges[e].a, edges[e].b) == 0)
            {
                // The border of a hole: the face closes over it.
                root(around[0]);
                for (std::size_t h = 0; h < faces[around[0]].holes.size(); ++h)
                    if (directionIn(faces[around[0]].holes[h], edges[e].a, edges[e].b) != 0)
                        filled[around[0]].push_back(h);
            }
            else
                for (const Id f : around)
                {
                    root(f);
                    doomed.insert(f);
                }
        }
        std::set<Id> doomedRoots;
        for (const Id f : doomed)
            doomedRoots.insert(root(f));
        std::map<Id, std::vector<Id>> groups;
        for (const auto& [f, p] : std::map<Id, Id>(parent))
            groups[root(f)].push_back(f);
        struct Mend
        {
            Plane plane;
            std::vector<Region> regions;
        };
        std::vector<Mend> mends;
        for (const auto& [r, members] : groups)
        {
            if (!doomedRoots.contains(r))
            {
                const Id largest = *std::ranges::max_element(members, {}, [&](Id f) { return area(f); });
                Mend mend{faces[largest].plane, {}};
                for (const Id f : members)
                {
                    Region region = regionOf(f);
                    region.look = faces[largest].look;
                    region.normal = faces[largest].plane.normal;
                    if (const auto holes = filled.find(f); holes != filled.end())
                    {
                        const std::set<std::size_t> which(holes->second.begin(), holes->second.end());
                        for (const std::size_t h : std::views::reverse(which))
                            region.loops.erase(region.loops.begin() + 1 + static_cast<std::ptrdiff_t>(h));
                    }
                    mend.regions.push_back(std::move(region));
                }
                mends.push_back(std::move(mend));
            }
            for (const Id f : members)
                removeFace(f);
        }
        std::set<Id> touched;
        for (const Id e : gone)
        {
            touched.insert(edges[e].a);
            touched.insert(edges[e].b);
            unlinkEdge(e);
        }
        Drawing quiet;
        quiet.makeFaces = false;
        for (const auto& mend : mends)
            rebuildPlane(mend.plane, mend.regions, {}, quiet);
        for (const Id v : touched)
            heal(v);
    }

    // ---- Push/Pull ---------------------------------------------------------------------------------

    std::optional<double> Mesh::pushLimit(Id face) const
    {
        const Face& f = faces[face];
        for (const Id e : faceEdges(face))
            if (edges[e].faces.size() < 2)
                return std::nullopt; // not a part of a body
        // What of the other faces lies behind this one, seen along its normal? The nearest of it stops the push, be it the other
        // side or a sloped face next to this one.
        const Vec3 right = anyPerpendicular(f.plane.normal), up = cross(f.plane.normal, right), origin = position(f.outer[0]);
        const auto flat = [&](Vec3 p) { return Vec3{dot(p - origin, right), dot(p - origin, up), -f.plane.distance(p)}; }; // z: how deep
        struct Piece
        {
            std::array<Vec3, 3> corners;
            Vec2 low, high;
        };
        const auto piecesOf = [&](Id g) {
            std::vector<Piece> pieces;
            const auto corners = triangles(g);
            for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
            {
                Piece one{{flat(corners[i]), flat(corners[i + 1]), flat(corners[i + 2])}, {}, {}};
                const auto [x0, x1] = std::minmax({one.corners[0].x, one.corners[1].x, one.corners[2].x});
                const auto [y0, y1] = std::minmax({one.corners[0].y, one.corners[1].y, one.corners[2].y});
                one.low = {x0, y0};
                one.high = {x1, y1};
                const auto& c = one.corners;
                const double turn = (c[1].x - c[0].x) * (c[2].y - c[0].y) - (c[1].y - c[0].y) * (c[2].x - c[0].x);
                if (turn < 0)
                    std::swap(one.corners[1], one.corners[2]);
                if (turn != 0)
                    pieces.push_back(one);
            }
            return pieces;
        };
        const std::vector<Piece> here = piecesOf(face);
        // What is left of a polygon where a linear function is not negative.
        const auto cut = [](std::vector<Vec3>& polygon, const auto& value) {
            std::vector<Vec3> left;
            for (std::size_t i = 0; i < polygon.size(); ++i)
            {
                const Vec3 a = polygon[i], b = polygon[(i + 1) % polygon.size()];
                const double atA = value(a), atB = value(b);
                if (atA >= 0)
                    left.push_back(a);
                if ((atA < 0) != (atB < 0))
                    left.push_back(lerp(a, b, atA / (atA - atB)));
            }
            polygon = std::move(left);
        };
        std::optional<double> limit;
        for (const Id g : faces.ids())
        {
            const Face& other = faces[g];
            if (g == face || dot(other.plane.normal, f.plane.normal) > -1e-6)
                continue; // it does not end the body in this direction
            if (limit && std::ranges::all_of(other.outer, [&](Id v) { return -f.plane.distance(position(v)) >= *limit; }))
                continue;
            for (const Piece& there : piecesOf(g))
                for (const Piece& one : here)
                {
                    if (there.high.x <= one.low.x + TOLERANCE || there.high.y <= one.low.y + TOLERANCE || there.low.x >= one.high.x - TOLERANCE || there.low.y >= one.high.y - TOLERANCE)
                        continue;
                    const auto common = [&](double within) {
                        std::vector<Vec3> polygon(there.corners.begin(), there.corners.end());
                        for (std::size_t k = 0; k < 3 && !polygon.empty(); ++k)
                        {
                            const Vec3 a = one.corners[k], b = one.corners[(k + 1) % 3];
                            const double side = std::hypot(b.x - a.x, b.y - a.y);
                            cut(polygon, [&](Vec3 p) { return ((b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x)) / side - within; });
                        }
                        cut(polygon, [](Vec3 p) { return p.z; });
                        return polygon;
                    };
                    // What only touches the border is not in the way.
                    if (common(2 * TOLERANCE).size() < 3)
                        continue;
                    const auto polygon = common(0);
                    if (polygon.empty())
                        continue;
                    const double depth = std::ranges::min(polygon, {}, &Vec3::z).z;
                    if (!limit || depth < *limit)
                        limit = depth <= TOLERANCE ? 0 : depth;
                }
        }
        return limit;
    }

    void Mesh::sweepUp(const std::vector<Seam>& lines)
    {
        std::set<Id> bare, seams;
        for (const auto& [from, to, mayMerge] : lines)
            for (const Id e : edgesAlong(from, to))
            {
                const auto& around = edges[e].faces;
                if (around.empty())
                    bare.insert(e);
                else if (mayMerge && around.size() == 2 && faces[around[0]].plane.coincides(faces[around[1]].plane, position(edges[e].a)) &&
                         dot(faces[around[0]].plane.normal, faces[around[1]].plane.normal) > 0)
                    seams.insert(e);
            }
        std::set<Id> corners;
        for (const auto* some : {&bare, &seams})
            for (const Id e : *some)
            {
                corners.insert(edges[e].a);
                corners.insert(edges[e].b);
            }
        for (const Id e : bare)
            unlinkEdge(e);
        erase(std::vector<Id>(seams.begin(), seams.end()), {});
        for (const Id v : corners)
            heal(v);
    }

    Id Mesh::pushPull(Id face, double by, bool keepStart)
    {
        if (!faces.has(face) || std::abs(by) <= TOLERANCE)
            return face;
        const Face start = faces[face];
        const Vec3 normal = start.plane.normal, move = normal * by;
        // One of a body's faces moves with the body; a face alone becomes the bottom of a new body.
        const auto border = faceEdges(face);
        const bool ofBody = std::ranges::all_of(border, [&](Id e) { return edges[e].faces.size() >= 2; });
        const auto mode = ofBody && !keepStart ? Region::Mode::Toggle : Region::Mode::Fill;

        struct Side
        {
            Vec3 a, b;
            Plane plane;
            Region region;
            Edge edge;
        };
        std::vector<Side> sides;
        struct Post
        {
            Vec3 at;
            bool soft;
            bool goesOn; ///< an edge arrives here from the other side, so this one continues it
        };
        std::vector<Post> posts;
        std::vector<const Loop*> loops{&start.outer};
        for (const auto& hole : start.holes)
            loops.push_back(&hole);
        const bool inwards = ofBody && by < 0;
        for (const Loop* loop : loops)
            for (std::size_t i = 0; i < loop->size(); ++i)
            {
                const Id before = (*loop)[(i + loop->size() - 1) % loop->size()], a = (*loop)[i], b = (*loop)[(i + 1) % loop->size()];
                const Id e = findEdge(a, b), last = findEdge(before, a);
                Side side{position(a), position(b), {}, {}, edges[e]};
                Vec3 outwards = normalized(cross(side.b - side.a, normal));
                if (inwards)
                    outwards = -outwards;
                side.plane = Plane::through(side.a, outwards);
                side.region = {{{side.a, side.b, side.b + move, side.a + move}}, start.look, outwards, mode};
                for (const Id g : edges[e].faces) // a side in the plane of a wall is a piece of that wall
                    if (g != face && faces[g].plane.coincides(side.plane, side.a) && faces[g].plane.contains(side.b))
                    {
                        side.region.look = faces[g].look;
                        side.region.normal = faces[g].plane.normal;
                    }
                sides.push_back(std::move(side));
                const Edge &one = edges[last], &two = edges[e];
                Post post{position(a), one.curve != NONE && one.curve == two.curve && curves.has(one.curve) && curves[one.curve].kind != Curve::Kind::Polygon, false};
                for (const Id other : vertices[a].edges)
                {
                    const Vec3 away = position(edges[other].other(a)) - position(a);
                    post.goesOn = post.goesOn || (parallel(away, move, 1e-5) && dot(away, move) < 0);
                    if (parallel(away, move, 1e-5) && edges[other].soft && edges[other].smooth)
                        post.soft = true;
                }
                posts.push_back(post);
            }

        if (ofBody && !keepStart)
            removeFace(face);
        else if (!ofBody && by > 0)
            reverse(face); // the bottom of the new body looks away from it

        // The edges, first of all: the pieces of each plane are found from them.
        std::map<Id, Id> curveOfCap;
        for (const Side& side : sides)
        {
            Drawing line;
            line.layer = side.edge.layer;
            line.soft = side.edge.soft;
            line.smooth = side.edge.smooth;
            if (side.edge.curve != NONE && curves.has(side.edge.curve))
            {
                const auto [at, fresh] = curveOfCap.try_emplace(side.edge.curve, NONE);
                if (fresh)
                {
                    Curve copy = curves[side.edge.curve];
                    copy.center += move;
                    at->second = curves.add(copy);
                }
                line.curve = at->second;
            }
            insertSegment(side.a + move, side.b + move, line);
        }
        for (const Post& post : posts)
        {
            Drawing line;
            line.layer = start.look.layer;
            line.soft = line.smooth = post.soft;
            insertSegment(post.at, post.at + move, line);
        }
        Drawing quiet;
        quiet.makeFaces = false;
        std::vector<char> done(sides.size(), 0);
        for (std::size_t i = 0; i < sides.size(); ++i)
        {
            if (done[i] != 0)
                continue;
            std::vector<Region> regions;
            for (std::size_t k = i; k < sides.size(); ++k)
                if (done[k] == 0 && sides[k].plane.coincides(sides[i].plane, sides[i].a) && sides[i].plane.contains(sides[k].a) && sides[i].plane.contains(sides[k].b))
                {
                    done[k] = 1;
                    regions.push_back(sides[k].region);
                }
            rebuildPlane(sides[i].plane, regions, {}, quiet);
        }
        Region cap{{}, start.look, ofBody || by > 0 ? normal : -normal, mode};
        for (const Loop* loop : loops)
        {
            auto& moved = cap.loops.emplace_back();
            for (const Id v : *loop)
                moved.push_back(position(v) + move);
        }
        if (!ofBody && by < 0)
            std::swap(cap.look.front, cap.look.back);
        const Plane capPlane = Plane::through(start.plane.normal * start.plane.offset + move, normal);
        const auto capFaces = rebuildPlane(capPlane, {cap}, {}, quiet);

        std::vector<Seam> seams;
        for (const Side& side : sides)
        {
            seams.push_back({side.a, side.b, ofBody && !keepStart});
            seams.push_back({side.a + move, side.b + move, false});
        }
        for (const Post& post : posts)
            seams.push_back({post.at, post.at + move, !post.goesOn});
        sweepUp(seams);
        // Where the moved face ended there may be none, and others around it made anew.
        const PlaneFrame frame(capPlane);
        std::vector<Vec2> outline;
        std::vector<std::vector<Vec2>> gaps;
        for (const auto& loop : cap.loops)
            (outline.empty() ? outline : gaps.emplace_back()) = flatten(frame, loop);
        if (const auto sample = pointInside(outline, gaps))
            for (const Id f : capFaces)
                if (faces.has(f) && faceContains(f, frame.to3D(*sample)))
                    return f;
        return NONE;
    }

    Mesh::Sweep Mesh::planSweep(Id face, std::vector<Vec3> path, bool closed, std::vector<char> soft) const
    {
        const auto failed = [](const char* why) {
            Sweep none;
            none.problem = why;
            return none;
        };
        if (closed && path.size() > 1 && same(path.front(), path.back()))
        {
            path.pop_back();
            soft.pop_back();
        }
        if (!faces.has(face) || path.size() < (closed ? 3U : 2U) || soft.size() != path.size())
            return failed("There is no path to follow.");
        const Face start = faces[face];
        const Vec3 normal = start.plane.normal;
        const auto direction = [&](std::size_t i) { return normalized(path[(i + 1) % path.size()] - path[i % path.size()]); };

        // Where on the path the profile is.
        if (!closed)
        {
            if (!start.plane.contains(path.front()) && start.plane.contains(path.back()))
            {
                std::ranges::reverse(path);
                std::ranges::reverse(soft);
            }
        }
        else
        {
            std::size_t best = 0;
            bool turned = false;
            double score = -1;
            for (std::size_t i = 0; i < path.size(); ++i)
            {
                const Vec3 a = path[i], b = path[(i + 1) % path.size()];
                const double da = start.plane.distance(a), db = start.plane.distance(b);
                const bool atA = std::abs(da) <= TOLERANCE, atB = std::abs(db) <= TOLERANCE;
                // At a corner in the plane of the profile, or on the way through that plane, rather than anywhere else.
                double s = std::abs(dot(normal, direction(i)));
                if (atA || atB || (da < 0) != (db < 0))
                {
                    const Vec3 through = atA ? a : atB ? b : lerp(a, b, da / (da - db));
                    double away = INFINITY;
                    for (const Vec3 c : points(start.outer))
                        away = std::min(away, distance(c, through));
                    s += 2 + 1 / (1 + away);
                }
                if (s > score + 1e-9)
                {
                    score = s;
                    best = i;
                    turned = atB && !atA;
                }
            }
            if (turned)
            {
                // The other way round, so that the way begins at the profile.
                best = (path.size() - (best + 1) % path.size()) % path.size();
                std::ranges::reverse(path);
                std::ranges::reverse(soft);
                best = (best + path.size() - 1) % path.size();
            }
            std::ranges::rotate(path, path.begin() + static_cast<std::ptrdiff_t>(best));
            std::ranges::rotate(soft, soft.begin() + static_cast<std::ptrdiff_t>(best));
        }
        const std::size_t legs = closed ? path.size() : path.size() - 1;
        const Vec3 first = direction(0);
        if (std::abs(dot(normal, first)) < 1e-3)
            return failed("The profile has to stand across the path.");

        // The profile at every corner of the path: carried there along the leg, onto the plane between two legs.
        std::vector<const Loop*> loops{&start.outer};
        for (const auto& hole : start.holes)
            loops.push_back(&hole);
        std::vector<Vec3> profile;
        std::vector<std::size_t> next;
        for (const Loop* loop : loops)
        {
            const std::size_t base = profile.size();
            for (std::size_t i = 0; i < loop->size(); ++i)
            {
                profile.push_back(position((*loop)[i]));
                next.push_back(base + (i + 1) % loop->size());
            }
        }
        const auto planeAt = [&](std::size_t corner) -> std::optional<Plane> {
            if (!closed && corner == 0)
                return start.plane.contains(path[0]) ? start.plane : Plane::through(path[0], first);
            if (!closed && corner == legs)
                return Plane::through(path[legs], direction(legs - 1));
            const Vec3 before = direction((corner + path.size() - 1) % path.size()), after = direction(corner % path.size());
            const Vec3 across = before + after;
            return length(across) < 1e-3 ? std::nullopt : std::optional(Plane::through(path[corner % path.size()], across));
        };
        std::vector<std::vector<Vec3>> sections;
        for (std::size_t corner = 0; corner <= legs; ++corner)
        {
            const auto plane = planeAt(corner);
            if (!plane)
                return failed("The path turns back on itself.");
            const Vec3 way = corner == 0 ? first : direction(corner - 1);
            const double slope = dot(plane->normal, way);
            if (std::abs(slope) < 1e-6)
                return failed("The profile has to stand across the path.");
            auto& section = sections.emplace_back();
            for (const Vec3 p : corner == 0 ? profile : sections[corner - 1])
                section.push_back(plane->contains(p) ? p : p - way * (plane->distance(p) / slope));
        }
        if (closed)
        {
            for (std::size_t i = 0; i < profile.size(); ++i)
                if (!same(sections.front()[i], sections.back()[i], 10 * TOLERANCE))
                    return failed("A path that is closed has to be flat.");
            sections.back() = sections.front();
        }
        return {"", std::move(path), std::move(soft), std::move(profile), std::move(next), std::move(sections)};
    }

    std::string Mesh::sweep(Id face, std::vector<Vec3> along, bool closed, std::vector<char> smooth)
    {
        const auto [problem, path, soft, profile, next, sections] = planSweep(face, std::move(along), closed, std::move(smooth));
        if (!problem.empty())
            return problem;
        const Face start = faces[face];
        const Vec3 normal = start.plane.normal;
        const auto direction = [&path](std::size_t i) { return normalized(path[(i + 1) % path.size()] - path[i % path.size()]); };
        const std::size_t legs = closed ? path.size() : path.size() - 1;
        const Vec3 first = direction(0);
        std::vector<const Loop*> loops{&start.outer};
        for (const auto& hole : start.holes)
            loops.push_back(&hole);

        struct Strip
        {
            Edge edge;
            bool soft; ///< the line that its first corner draws
        };
        std::vector<Strip> strips;
        for (const Loop* loop : loops)
            for (std::size_t i = 0; i < loop->size(); ++i)
            {
                const Id e = findEdge((*loop)[i], (*loop)[(i + 1) % loop->size()]), last = findEdge((*loop)[(i + loop->size() - 1) % loop->size()], (*loop)[i]);
                const Id curve = edges[e].curve;
                strips.push_back({edges[e], curve != NONE && curve == edges[last].curve && curves.has(curve) && curves[curve].kind != Curve::Kind::Polygon});
            }

        const auto border = faceEdges(face);
        const bool ofBody = std::ranges::all_of(border, [&](Id e) { return edges[e].faces.size() >= 2; });
        const auto mode = ofBody ? Region::Mode::Toggle : Region::Mode::Fill;
        const bool ahead = dot(normal, first) > 0, inwards = ofBody && !ahead;
        std::vector<Seam> seams;
        struct Side
        {
            Vec3 at;
            Plane plane;
            Region region;
        };
        std::vector<Side> sides;
        for (std::size_t leg = 0; leg < legs; ++leg)
            for (std::size_t i = 0; i < profile.size(); ++i)
            {
                const Vec3 a = sections[leg][i], b = sections[leg][next[i]], c = sections[leg + 1][next[i]], d = sections[leg + 1][i];
                std::vector<Vec3> corners;
                for (const Vec3 p : {a, b, c, d})
                    if (corners.empty() || (!same(corners.back(), p) && !same(corners.front(), p)))
                        corners.push_back(p);
                if (corners.size() < 3 || length(loopNormal(corners)) < TOLERANCE)
                    continue;
                Vec3 outwards = normalized(cross(b - a, direction(leg))) * (ahead ? 1.0 : -1.0);
                if (outwards == Vec3{})
                    continue;
                if (inwards)
                    outwards = -outwards;
                sides.push_back({a, Plane::through(a, outwards), Region{{corners}, start.look, outwards, mode}});
            }
        if (sides.empty())
            return "The path is too short for this profile.";

        if (!closed && ofBody)
            removeFace(face);
        else if (closed && !ofBody)
        {
            // The profile stays inside of what it makes, where nobody sees it.
            removeFace(face);
            for (const Id e : border)
                if (edges[e].faces.empty())
                    unlinkEdge(e);
        }
        for (std::size_t i = 0; i < profile.size(); ++i)
            seams.push_back({profile[i], profile[next[i]], false});
        for (std::size_t corner = 0; corner < (closed ? legs : legs + 1); ++corner)
        {
            const bool end = !closed && (corner == 0 || corner == legs);
            Id copyOf = NONE, copy = NONE;
            for (std::size_t i = 0; i < profile.size(); ++i)
            {
                const Vec3 a = sections[corner][i], b = sections[corner][next[i]];
                if (same(a, b))
                    continue;
                Drawing line;
                line.layer = strips[i].edge.layer;
                line.soft = strips[i].edge.soft || (!end && soft[corner] != 0);
                line.smooth = strips[i].edge.smooth || (!end && soft[corner] != 0);
                if (end && strips[i].edge.curve != NONE && curves.has(strips[i].edge.curve))
                {
                    if (copyOf != strips[i].edge.curve)
                    {
                        copyOf = strips[i].edge.curve;
                        Curve curve = curves[copyOf];
                        curve.kind = curve.kind == Curve::Kind::Polygon ? curve.kind : Curve::Kind::Freehand;
                        copy = curves.add(curve);
                    }
                    line.curve = copy;
                }
                insertSegment(a, b, line);
                seams.push_back({a, b, false});
            }
        }
        for (std::size_t leg = 0; leg < legs; ++leg)
            for (std::size_t i = 0; i < profile.size(); ++i)
            {
                if (same(sections[leg][i], sections[leg + 1][i]))
                    continue;
                Drawing line;
                line.layer = start.look.layer;
                line.soft = line.smooth = strips[i].soft;
                insertSegment(sections[leg][i], sections[leg + 1][i], line);
                seams.push_back({sections[leg][i], sections[leg + 1][i], ofBody});
            }
        if (!closed)
            for (const bool last : {false, true})
            {
                if (!last && ofBody)
                    continue; // it opens into the body there
                const auto& section = last ? sections.back() : sections.front();
                const Vec3 way = last ? direction(legs - 1) : -first;
                Region cap{{}, start.look, inwards ? -way : way, mode};
                for (std::size_t from = 0; const Loop* loop : loops)
                {
                    cap.loops.emplace_back(section.begin() + static_cast<std::ptrdiff_t>(from), section.begin() + static_cast<std::ptrdiff_t>(from + loop->size()));
                    from += loop->size();
                }
                sides.push_back({section[0], Plane::through(section[0], cap.normal), std::move(cap)});
            }
        Drawing quiet;
        quiet.makeFaces = false;
        std::vector<char> done(sides.size(), 0);
        for (std::size_t i = 0; i < sides.size(); ++i)
        {
            if (done[i] != 0)
                continue;
            std::vector<Region> regions;
            for (std::size_t k = i; k < sides.size(); ++k)
                if (done[k] == 0 && std::ranges::all_of(sides[k].region.loops[0], [&](Vec3 p) { return sides[i].plane.contains(p); }))
                {
                    done[k] = 1;
                    regions.push_back(sides[k].region);
                }
            rebuildPlane(sides[i].plane, regions, {}, quiet);
        }
        sweepUp(seams);
        return {};
    }

    // ---- moving ------------------------------------------------------------------------------------

    void Mesh::foldFace(Id face)
    {
        const Face old = faces[face];
        const auto corners = triangleVertices(face);
        removeFace(face);
        for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
            addFace({corners[i], corners[i + 1], corners[i + 2]}, {}, old.look);
    }

    void Mesh::mergeVertices(Id from, Id into)
    {
        if (from == into || !vertices.has(from) || !vertices.has(into))
            return;
        std::set<Id> around;
        for (const Id e : vertices[from].edges)
            around.insert(edges[e].faces.begin(), edges[e].faces.end());
        std::vector<Face> again;
        for (const Id f : around)
        {
            again.push_back(faces[f]);
            removeFace(f);
        }
        for (const Id e : std::vector<Id>(vertices[from].edges))
        {
            Edge edge = edges[e];
            const Id other = edge.other(from);
            eraseValue(vertices[from].edges, e);
            eraseValue(vertices[other].edges, e);
            edges.remove(e);
            if (other == into || findEdge(other, into) != NONE)
                continue;
            edge.a = other;
            edge.b = into;
            edge.faces.clear();
            const Id made = edges.add(std::move(edge));
            vertices[other].edges.push_back(made);
            vertices[into].edges.push_back(made);
        }
        vertices.remove(from);
        for (Face& face : again)
        {
            const auto replace = [&](Loop& loop) { std::ranges::replace(loop, from, into); };
            replace(face.outer);
            for (auto& hole : face.holes)
                replace(hole);
            addFace(face.outer, face.holes, face.look);
        }
        dropLooseVertex(into);
    }

    Id Mesh::joinWithNear(Id vertex, const Index* index)
    {
        const Vec3 p = position(vertex);
        Box here;
        here.add(p);
        Id near = NONE;
        double nearest = TOLERANCE * TOLERANCE;
        eachVertexNear(here, index, [&](Id w) {
            if (const Vec3 d = position(w) - p; w != vertex && dot(d, d) <= nearest)
            {
                nearest = dot(d, d);
                near = w;
            }
        });
        if (near == NONE)
            return vertex;
        mergeVertices(vertex, near);
        return near;
    }

    std::vector<Id> Mesh::thoseThatMeet(const std::set<Id>& some) const
    {
        // They are put into the boxes of a grid, so that everything else is compared only with those in the same box.
        Box all;
        for (const Id v : some)
            all.add(position(v));
        const double size = std::max(1.0, all.diagonal() / std::sqrt(static_cast<double>(some.size())));
        using Place = std::array<std::int64_t, 3>;
        const auto placeOf = [&](Vec3 p) {
            const auto number = [&](double x, double low) { return static_cast<std::int64_t>(std::floor((x - low) / size)); };
            return Place{number(p.x, all.low.x), number(p.y, all.low.y), number(p.z, all.low.z)};
        };
        std::map<Place, std::vector<Id>> grid;
        for (const Id v : some)
            grid[placeOf(position(v))].push_back(v);
        std::set<Id> met;
        const Vec3 room{2 * TOLERANCE, 2 * TOLERANCE, 2 * TOLERANCE};
        const auto compare = [&](Vec3 a, Vec3 b, Id first, Id second) {
            Box box;
            box.add(a);
            box.add(b);
            box.low -= room;
            box.high += room;
            if (!box.overlaps(all))
                return;
            box.low = {std::max(box.low.x, all.low.x), std::max(box.low.y, all.low.y), std::max(box.low.z, all.low.z)};
            box.high = {std::min(box.high.x, all.high.x), std::min(box.high.y, all.high.y), std::min(box.high.z, all.high.z)};
            const auto look = [&](const std::vector<Id>& there) {
                for (const Id v : there)
                    if (v != first && v != second)
                        if (const Vec3 p = position(v); same(lerp(a, b, nearestOnSegment(a, b, p)), p, 2 * TOLERANCE))
                            met.insert(v);
            };
            const Place low = placeOf(box.low), high = placeOf(box.high);
            if (static_cast<double>(high[0] - low[0] + 1) * static_cast<double>(high[1] - low[1] + 1) * static_cast<double>(high[2] - low[2] + 1) > static_cast<double>(grid.size()))
            {
                for (const auto& [place, there] : grid)
                    if (place[0] >= low[0] && place[0] <= high[0] && place[1] >= low[1] && place[1] <= high[1] && place[2] >= low[2] && place[2] <= high[2])
                        look(there);
                return;
            }
            for (auto x = low[0]; x <= high[0]; ++x)
                for (auto y = low[1]; y <= high[1]; ++y)
                    for (auto z = low[2]; z <= high[2]; ++z)
                        if (const auto there = grid.find({x, y, z}); there != grid.end())
                            look(there->second);
        };
        for (const Id v : vertices.ids())
            compare(position(v), position(v), v, v);
        for (const Id e : edges.ids())
        {
            const auto [a, b] = ends(e);
            compare(a, b, edges[e].a, edges[e].b);
        }
        return {met.begin(), met.end()};
    }

    void Mesh::moveVertices(const std::map<Id, Vec3>& to, const std::set<Id>& turned)
    {
        std::set<Id> moved, touched = turned;
        std::map<Id, Vec3> old;
        for (const auto& [v, p] : to)
            if (vertices.has(v) && vertices[v].position != p)
            {
                old.emplace(v, vertices[v].position);
                vertices[v].position = p;
                moved.insert(v);
                for (const Id e : vertices[v].edges)
                    touched.insert(edges[e].faces.begin(), edges[e].faces.end());
            }
        if (moved.empty() && touched.empty())
            return;
        // What the corners of a face do, its texture does; where they do different things it stays in its place.
        const auto wayOf = [&](const Loop& loop, const Plane& plane) -> std::function<Vec3(Vec3)> {
            const auto was = [&](Id v) {
                const auto at = old.find(v);
                return at == old.end() ? position(v) : at->second;
            };
            const Vec3 o = was(loop[0]), target = position(loop[0]);
            for (std::size_t i = 1; i + 1 < loop.size(); ++i)
            {
                const Vec3 a = was(loop[i]) - o, b = was(loop[i + 1]) - o, n = cross(a, b);
                if (dot(n, n) < 1e-9)
                    continue;
                const auto go = [=, a2 = position(loop[i]) - target, b2 = position(loop[i + 1]) - target](Vec3 p) {
                    const Vec3 d = p - o;
                    return target + a2 * (dot(cross(d, b), n) / dot(n, n)) + b2 * (dot(cross(a, d), n) / dot(n, n));
                };
                if (std::ranges::all_of(loop, [&](Id v) { return same(go(was(v)), position(v)); }))
                    return go;
                break;
            }
            return [plane](Vec3 p) { return plane.project(p); };
        };
        // Faces take their new planes, or are folded.
        for (const Id f : touched)
        {
            Face& face = faces[f];
            const auto corners = points(face.outer);
            const Vec3 normal = loopNormal(corners);
            if (length(normal) <= TOLERANCE * TOLERANCE)
            {
                removeFace(f);
                continue;
            }
            Vec3 middle;
            for (const Vec3 p : corners)
                middle += p / static_cast<double>(corners.size());
            const Plane plane = Plane::through(middle, normal);
            bool flat = std::ranges::all_of(corners, [&](Vec3 p) { return plane.contains(p); });
            for (const auto& hole : face.holes)
                flat = flat && std::ranges::all_of(hole, [&](Id v) { return plane.contains(position(v)); });
            if (flat)
            {
                const Plane before = std::exchange(face.plane, plane);
                if (face.look.frontPlacement || face.look.backPlacement)
                    carryTextures(face, before, wayOf(face.outer, plane));
                if (area(f) <= 0) // nothing is left beside its holes
                    removeFace(f);
            }
            else
                foldFace(f); // the old plane still tells how to divide it
        }
        // Circles and arcs keep their centre only while all of them moves alike; what was bent is a chain like any other.
        std::set<Id> bent;
        for (const Id v : moved)
            for (const Id e : vertices[v].edges)
                if (edges[e].curve != NONE)
                    bent.insert(edges[e].curve);
        for (const Id c : bent)
        {
            if (!curves.has(c))
                continue;
            bool alike = true;
            for (const Id e : edges.ids())
                if (edges[e].curve == c)
                    for (const Id v : {edges[e].a, edges[e].b})
                        if (std::abs(distance(position(v), curves[c].center) - curves[c].radius) > TOLERANCE)
                            alike = false;
            if (!alike)
                curves[c].kind = curves[c].kind == Curve::Kind::Polygon ? Curve::Kind::Polygon : Curve::Kind::Freehand;
        }
        // What has met joins.
        for (const Id v : thoseThatMeet(moved))
        {
            if (!vertices.has(v))
                continue;
            const Vec3 p = position(v);
            if (joinWithNear(v) != v)
                continue;
            for (const Id e : edges.ids())
            {
                if (edges[e].a == v || edges[e].b == v)
                    continue;
                const auto [a, b] = ends(e);
                if (const Vec3 foot = lerp(a, b, nearestOnSegment(a, b, p)); same(foot, p))
                {
                    const Id there = splitEdge(e, foot);
                    mergeVertices(v, there);
                    if (vertices.has(there))
                        (void)joinWithNear(there);
                    break;
                }
            }
        }
    }

    void Mesh::transform(const Transform& by)
    {
        for (const Id v : vertices.ids())
            vertices[v].position = by.point(vertices[v].position);
        const bool mirrored = by.isMirrored();
        for (const Id f : faces.ids())
        {
            Face& face = faces[f];
            if (mirrored)
            {
                std::ranges::reverse(face.outer);
                for (auto& hole : face.holes)
                    std::ranges::reverse(hole);
            }
            const auto corners = points(face.outer);
            Vec3 middle;
            for (const Vec3 p : corners)
                middle += p / static_cast<double>(corners.size());
            const Plane before = std::exchange(face.plane, Plane::through(middle, loopNormal(corners)));
            carryTextures(face, before, [&](Vec3 p) { return by.point(p); });
        }
        const double sx = length(by.x), sy = length(by.y), sz = length(by.z);
        const bool even = std::abs(sx - sy) < 1e-9 * sx && std::abs(sx - sz) < 1e-9 * sx;
        for (const Id c : curves.ids())
        {
            Curve& curve = curves[c];
            curve.center = by.point(curve.center);
            curve.normal = by.normal(curve.normal);
            curve.radius *= sx;
            if (!even && curve.kind != Curve::Kind::Polygon)
                curve.kind = Curve::Kind::Freehand;
        }
    }

    // ---- from one mesh to another ------------------------------------------------------------------

    Mesh Mesh::extract(const std::set<Id>& someEdges, const std::set<Id>& someFaces) const
    {
        Mesh part;
        std::map<Id, Id> vertexOf, curveOf;
        const auto vertex = [&](Id v) {
            const auto [at, fresh] = vertexOf.try_emplace(v, NONE);
            if (fresh)
                at->second = part.addVertex(position(v));
            return at->second;
        };
        std::set<Id> all = someEdges;
        for (const Id f : someFaces)
            for (const Id e : faceEdges(f))
                all.insert(e);
        for (const Id e : all)
        {
            const Edge& edge = edges[e];
            const Id made = part.addEdge(vertex(edge.a), vertex(edge.b));
            Edge& copy = part.edges[made];
            copy.layer = edge.layer;
            copy.material = edge.material;
            copy.soft = edge.soft;
            copy.smooth = edge.smooth;
            copy.hidden = edge.hidden;
            if (edge.curve != NONE && curves.has(edge.curve))
            {
                const auto [at, fresh] = curveOf.try_emplace(edge.curve, NONE);
                if (fresh)
                    at->second = part.curves.add(curves[edge.curve]);
                copy.curve = at->second;
            }
        }
        const auto loopOf = [&](const Loop& loop) {
            Loop copy;
            for (const Id v : loop)
                copy.push_back(vertex(v));
            return copy;
        };
        for (const Id f : someFaces)
        {
            std::vector<Loop> holes;
            for (const auto& hole : faces[f].holes)
                holes.push_back(loopOf(hole));
            if (const Id made = part.addFace(loopOf(faces[f].outer), std::move(holes), faces[f].look); made != NONE)
                part.faces[made].plane = faces[f].plane;
        }
        return part;
    }

    namespace
    {
        /// Which of some boxes touch one of the others.
        class Boxes
        {
        public:
            explicit Boxes(std::vector<Box> all) : all_(std::move(all))
            {
                std::ranges::sort(all_, {}, [](const Box& b) { return b.low.x; });
                double reach = -std::numeric_limits<double>::infinity();
                for (const Box& b : all_)
                    reach_.push_back(reach = std::max(reach, b.high.x));
            }
            [[nodiscard]] bool touch(const Box& box) const
            {
                constexpr double MARGIN = 2 * TOLERANCE;
                auto i = std::ranges::upper_bound(all_, box.high.x + MARGIN, {}, [](const Box& b) { return b.low.x; }) - all_.begin();
                // Those further to the left do not reach that far any more.
                for (; i > 0 && reach_[static_cast<std::size_t>(i - 1)] >= box.low.x - MARGIN; --i)
                    if (all_[static_cast<std::size_t>(i - 1)].overlaps(box, MARGIN))
                        return true;
                return false;
            }

        private:
            std::vector<Box> all_;
            std::vector<double> reach_;
        };
    }

    Mesh::Change Mesh::insert(const Mesh& other, const Transform& at, bool sticky)
    {
        Mesh moved = other;
        if (!at.isIdentity())
            moved.transform(at);
        Change change;
        std::map<Id, Id> curveOf;
        for (const Id c : moved.curves.ids())
            curveOf[c] = curves.add(moved.curves[c]);

        // Only what touches something that is there has to be joined to it. The rest is taken over as it is.
        std::vector<char> nearEdge(moved.edges.bound(), 0), nearFace(moved.faces.bound(), 0);
        if (sticky && !empty())
        {
            const auto boxOf = [](const Mesh& mesh, const Loop& loop) {
                Box box;
                for (const Id v : loop)
                    box.add(mesh.position(v));
                return box;
            };
            Box whole;
            for (const Id v : moved.vertices.ids())
                whole.add(moved.position(v));
            std::vector<Box> there;
            const auto add = [&](const Box& box) {
                if (box.overlaps(whole, 2 * TOLERANCE))
                    there.push_back(box);
            };
            for (const Id e : edges.ids())
                add(boxOf(*this, {edges[e].a, edges[e].b}));
            for (const Id f : faces.ids())
                add(boxOf(*this, faces[f].outer));
            const Boxes boxes(std::move(there));
            // What has become very small may have to be joined within itself, too.
            for (const Id e : moved.edges.ids())
                nearEdge[e] = moved.edgeLength(e) < 4 * TOLERANCE || boxes.touch(boxOf(moved, {moved.edges[e].a, moved.edges[e].b})) ? 1 : 0;
            for (const Id f : moved.faces.ids())
                nearFace[f] = std::ranges::any_of(moved.faceEdges(f), [&](Id e) { return nearEdge[e] != 0; }) || boxes.touch(boxOf(moved, moved.faces[f].outer)) ? 1 : 0;
        }

        std::map<Id, Id> vertexOf;
        const auto vertex = [&](Id v) {
            const auto [known, isNew] = vertexOf.try_emplace(v, NONE);
            if (isNew)
                known->second = addVertex(moved.position(v));
            return known->second;
        };
        for (const Id e : moved.edges.ids())
        {
            if (nearEdge[e] != 0)
                continue;
            Edge edge = moved.edges[e];
            const Id made = addEdge(vertex(edge.a), vertex(edge.b));
            edge.a = edges[made].a;
            edge.b = edges[made].b;
            edge.faces.clear();
            edge.curve = edge.curve == NONE ? NONE : curveOf[edge.curve];
            edges[made] = std::move(edge);
            change.edges.push_back(made);
        }

        std::optional<Index> index;
        if (std::ranges::contains(nearEdge, 1))
            index.emplace(*this);
        std::vector<std::pair<Vec3, Vec3>> lines;
        for (const Id e : moved.edges.ids())
        {
            if (nearEdge[e] == 0)
                continue;
            const Edge& edge = moved.edges[e];
            Drawing line;
            line.layer = edge.layer;
            line.soft = edge.soft;
            line.smooth = edge.smooth;
            line.curve = edge.curve == NONE ? NONE : curveOf[edge.curve];
            const auto [a, b] = moved.ends(e);
            for (const Id made : insertSegment(a, b, line, &*index))
            {
                edges[made].hidden = edge.hidden;
                edges[made].material = edge.material;
            }
            lines.emplace_back(a, b);
        }
        Drawing quiet;
        quiet.makeFaces = false;
        if (!lines.empty())
        {
            std::set<Id> along;
            for (const auto& [a, b] : lines)
                for (const Id e : edgesAlong(a, b, &*index))
                    along.insert(e);
            findFaces({along.begin(), along.end()}, quiet); // the new edges divide the faces that are there
            along.insert(change.edges.begin(), change.edges.end());
            change.edges.assign(along.begin(), along.end());
        }

        for (const Id f : moved.faces.ids())
        {
            if (nearFace[f] != 0)
                continue;
            Face face = moved.faces[f];
            for (Id& v : face.outer)
                v = vertexOf[v];
            for (auto& hole : face.holes)
                for (Id& v : hole)
                    v = vertexOf[v];
            if (const Id made = addFace(face.outer, face.holes, face.look); made != NONE)
            {
                faces[made].plane = face.plane;
                change.faces.push_back(made);
            }
        }
        for (const Id f : moved.faces.ids())
        {
            if (nearFace[f] != 1)
                continue;
            const Plane plane = moved.faces[f].plane;
            std::vector<Region> regions;
            for (const Id g : moved.faces.ids())
                if (nearFace[g] == 1 && moved.faces[g].plane.coincides(plane, moved.position(moved.faces[g].outer[0])))
                {
                    nearFace[g] = 2; // done
                    regions.push_back(moved.regionOf(g));
                }
            for (const Id made : rebuildPlane(plane, regions, {}, quiet))
                change.faces.push_back(made);
        }
        std::ranges::sort(change.faces);
        change.faces.erase(std::ranges::unique(change.faces).begin(), change.faces.end());
        std::erase_if(change.faces, [&](Id f) { return !faces.has(f); });
        return change;
    }

    std::vector<std::string> Mesh::problems() const
    {
        std::vector<std::string> found;
        const auto report = [&](const auto&... parts) {
            std::ostringstream text;
            (text << ... << parts);
            found.push_back(text.str());
        };
        for (const Id v : vertices.ids())
        {
            const Vec3 p = position(v);
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                report("vertex ", v, " is nowhere");
            if (vertices[v].edges.empty())
                report("vertex ", v, " has no edge");
            for (const Id e : vertices[v].edges)
                if (!edges.has(e) || (edges[e].a != v && edges[e].b != v))
                    report("vertex ", v, " names edge ", e, ", which does not end there");
        }
        std::set<std::pair<Id, Id>> pairs;
        for (const Id e : edges.ids())
        {
            const Edge& edge = edges[e];
            if (edge.a == edge.b || !vertices.has(edge.a) || !vertices.has(edge.b))
            {
                report("edge ", e, " has no two ends");
                continue;
            }
            if (!pairs.emplace(std::minmax(edge.a, edge.b)).second)
                report("edge ", e, " is there twice");
            for (const Id v : {edge.a, edge.b})
                if (std::ranges::count(vertices[v].edges, e) != 1)
                    report("edge ", e, " is not named once by vertex ", v);
            if (edgeLength(e) <= TOLERANCE / 2)
                report("edge ", e, " has no length");
            for (const Id f : edge.faces)
                if (!faces.has(f) || directionIn(faces[f], edge.a, edge.b) == 0)
                    report("edge ", e, " names face ", f, ", which does not have it");
            if (edge.curve != NONE && !curves.has(edge.curve))
                report("edge ", e, " names a curve that is not there");
        }
        for (const Id f : faces.ids())
        {
            const Face& face = faces[f];
            if (std::abs(length(face.plane.normal) - 1) > 1e-9)
                report("face ", f, " has no normal");
            const auto check = [&](const Loop& loop, bool outer) {
                if (loop.size() < 3)
                    report("face ", f, " has a loop of ", loop.size());
                for (std::size_t i = 0; i < loop.size(); ++i)
                {
                    if (!vertices.has(loop[i]))
                    {
                        report("face ", f, " names vertex ", loop[i], ", which is not there");
                        return;
                    }
                    if (!face.plane.contains(position(loop[i]), 4 * TOLERANCE))
                        report("face ", f, " is not flat at vertex ", loop[i], ": ", face.plane.distance(position(loop[i])));
                    const Id e = findEdge(loop[i], loop[(i + 1) % loop.size()]);
                    if (e == NONE)
                        report("face ", f, " lacks an edge");
                    else if (std::ranges::count(edges[e].faces, f) != 1)
                        report("face ", f, " is not named once by edge ", e);
                }
                if (outer && dot(loopNormal(points(loop)), face.plane.normal) <= 0)
                    report("face ", f, " is turned against its normal");
            };
            check(face.outer, true);
            for (const auto& hole : face.holes)
                check(hole, false);
            if (area(f) <= 0)
                report("face ", f, " has no area");
        }
        return found;
    }

    int Mesh::repair()
    {
        int removed = 0;
        const auto isNowhere = [&](Id v) {
            const Vec3 p = position(v);
            return !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z);
        };
        const auto isSound = [&](Id f) {
            const Face& face = faces[f];
            if (!(std::abs(length(face.plane.normal) - 1) <= 1e-9))
                return false;
            const auto fits = [&](const Loop& loop) {
                if (loop.size() < 3)
                    return false;
                for (std::size_t i = 0; i < loop.size(); ++i)
                {
                    if (!vertices.has(loop[i]) || !face.plane.contains(position(loop[i]), 4 * TOLERANCE))
                        return false;
                    const Id e = findEdge(loop[i], loop[(i + 1) % loop.size()]);
                    if (e == NONE || std::ranges::count(edges[e].faces, f) != 1)
                        return false;
                }
                return true;
            };
            return fits(face.outer) && std::ranges::all_of(face.holes, fits) && dot(loopNormal(points(face.outer)), face.plane.normal) > 0 && area(f) > 0;
        };
        for (const Id f : faces.ids().list())
            if (!isSound(f))
            {
                removeFace(f);
                ++removed;
            }
        for (const Id e : edges.ids().list())
            if (edges.has(e) && (isNowhere(edges[e].a) || isNowhere(edges[e].b) || edgeLength(e) <= TOLERANCE / 2))
            {
                removed += 1 + static_cast<int>(edges[e].faces.size());
                removeEdge(e);
            }
        for (const Id v : vertices.ids().list())
            dropLooseVertex(v);
        return removed;
    }
}
