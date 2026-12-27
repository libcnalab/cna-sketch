// SPDX-License-Identifier: MIT
#include "core/Edit.hpp"

#include "core/Import.hpp"
#include "core/Openings.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace sketch
{
    namespace
    {
        std::set<Id> verticesOf(const Mesh& mesh, const Selection& entities)
        {
            std::set<Id> all;
            for (const Entity& e : entities)
                if (e.kind == Entity::Kind::Edge && mesh.edges.has(e.id))
                    all.insert({mesh.edges[e.id].a, mesh.edges[e.id].b});
                else if (e.kind == Entity::Kind::Face && mesh.faces.has(e.id))
                {
                    all.insert(mesh.faces[e.id].outer.begin(), mesh.faces[e.id].outer.end());
                    for (const auto& hole : mesh.faces[e.id].holes)
                        all.insert(hole.begin(), hole.end());
                }
            return all;
        }

        bool isUniform(const Transform& by)
        {
            const double sx = length(by.x), sy = length(by.y), sz = length(by.z);
            return std::abs(sx - sy) < 1e-9 * sx && std::abs(sx - sz) < 1e-9 * sx;
        }

        Guide moved(Guide guide, const Transform& by)
        {
            guide.point = by.point(guide.point);
            if (guide.isLine())
                guide.direction = normalized(by.vector(guide.direction));
            if (guide.from)
                guide.from = by.point(*guide.from);
            return guide;
        }
        Note moved(Note note, const Transform& by)
        {
            // The text stays as far from its place as it was.
            note.anchor = by.point(note.anchor);
            return note;
        }
        Dimension moved(Dimension dimension, const Transform& by)
        {
            dimension.a = by.point(dimension.a);
            dimension.b = by.point(dimension.b);
            dimension.offset = by.vector(dimension.offset);
            return dimension;
        }
        /// Only the text goes, and the arrow stays at its place.
        Note slid(Note note, Vec3 by)
        {
            note.offset += by;
            return note;
        }
        /// Only the line goes, and what is measured stays.
        Dimension slid(Dimension dimension, Vec3 by)
        {
            if (dimension.kind == Dimension::Kind::Linear)
            {
                const Vec3 along = normalized(dimension.b - dimension.a), to = dimension.offset + by;
                dimension.offset = to - along * dot(to, along);
                return dimension;
            }
            // The text goes around the circle, and the line with it.
            const Vec3 center = dimension.center(), text = dimension.b + dimension.offset + by, way = normalized(text - center);
            if (way == Vec3{})
                return dimension;
            dimension.b = center + way * distance(dimension.b, center);
            if (dimension.kind == Dimension::Kind::Diameter)
                dimension.a = center * 2 - dimension.b;
            dimension.offset = text - dimension.b;
            return dimension;
        }
        /// The places of a list with gaps are no range for the algorithms.
        template <typename Ids, typename Test>
        bool anyOf(const Ids& ids, const Test& test)
        {
            for (const Id id : ids)
                if (test(id))
                    return true;
            return false;
        }
        bool isOnEdge(Vec3 a, Vec3 b, Vec3 p) { return same(lerp(a, b, nearestOnSegment(a, b, p)), p); }

        /// Whether a place is on something in a definition, at any depth.
        bool isOn(const Model& model, Id definition, Vec3 p)
        {
            const Box box = model.bounds(definition);
            if (box.isEmpty() || p.x < box.low.x - TOLERANCE || p.y < box.low.y - TOLERANCE || p.z < box.low.z - TOLERANCE || p.x > box.high.x + TOLERANCE || p.y > box.high.y + TOLERANCE || p.z > box.high.z + TOLERANCE)
                return false;
            const Definition& d = model.definition(definition);
            return anyOf(d.mesh.edges.ids(), [&](Id e) { return isOnEdge(d.mesh.position(d.mesh.edges[e].a), d.mesh.position(d.mesh.edges[e].b), p); }) ||
                   anyOf(d.mesh.faces.ids(), [&](Id f) { return d.mesh.faces[f].plane.contains(p) && d.mesh.faceContains(f, p); }) ||
                   anyOf(d.instances.ids(), [&](Id i) { return isOn(model, d.instances[i].definition, d.instances[i].at.inverse().point(p)); });
        }

        /// The line stays as far away, at a right angle to what is measured.
        void squareUp(Dimension& one)
        {
            const Vec3 along = normalized(one.b - one.a), out = one.offset - along * dot(one.offset, along);
            if (normalized(out) != Vec3{})
                one.offset = normalized(out) * length(one.offset);
        }
        /// Dimensions and texts stay with what they were put on: those of their ends that lie on something that moves, go with it.
        template <typename OnWhatMoves>
        void takeAlong(Definition& d, const Selection& moving, const Transform& by, const OnWhatMoves& goes, const std::vector<Vec3>& centers)
        {
            for (const Id n : d.dimensions.ids())
            {
                if (moving.contains({Entity::Kind::Dimension, n}))
                    continue;
                Dimension& one = d.dimensions[n];
                if (one.kind != Dimension::Kind::Linear)
                {
                    if (std::ranges::any_of(centers, [&](Vec3 c) { return same(c, one.center()); }) || (goes(one.b) && goes(one.center())))
                        one = moved(one, by);
                    continue;
                }
                const bool a = goes(one.a), b = goes(one.b);
                if (a && b)
                    one = moved(one, by);
                else if (a || b)
                {
                    (a ? one.a : one.b) = by.point(a ? one.a : one.b);
                    squareUp(one);
                }
            }
            for (const Id n : d.notes.ids())
                if (!d.notes[n].onScreen && !moving.contains({Entity::Kind::Note, n}) && goes(d.notes[n].anchor))
                    d.notes[n] = moved(d.notes[n], by);
        }
        Section moved(Section section, const Transform& by)
        {
            section.plane = by.plane(section.plane);
            section.center = section.plane.project(by.point(section.center));
            return section;
        }

        /// Whether an edge has met something it is not joined to.
        bool hasMet(const Mesh& mesh, Id edge)
        {
            const Edge& e = mesh.edges[edge];
            const auto [a, b] = mesh.ends(edge);
            Box box;
            box.add(a);
            box.add(b);
            for (const Id other : mesh.edges.ids())
            {
                const Edge& o = mesh.edges[other];
                if (other == edge)
                    continue;
                const auto [c, d] = mesh.ends(other);
                Box around;
                around.add(c);
                around.add(d);
                if (!box.overlaps(around))
                    continue;
                const auto inside = [](Vec3 from, Vec3 to, Vec3 p) {
                    return !same(p, from) && !same(p, to) && same(lerp(from, to, nearestOnSegment(from, to, p)), p);
                };
                if (inside(a, b, c) || inside(a, b, d) || inside(c, d, a) || inside(c, d, b))
                    return true;
                if (o.a == e.a || o.a == e.b || o.b == e.a || o.b == e.b)
                    continue;
                const Vec3 u = b - a, v = d - c;
                if (const auto near = nearestOfLines(a, u, c, v); near && near->first > 0 && near->first < 1 && near->second > 0 && near->second < 1 && same(a + u * near->first, c + v * near->second))
                    return true;
            }
            for (const Id f : mesh.faces.ids())
            {
                const Face& face = mesh.faces[f];
                if (std::ranges::find(e.faces, f) != e.faces.end() || !face.plane.contains(a) || !face.plane.contains(b))
                    continue;
                for (const double t : {0.02, 0.5, 0.98})
                    if (mesh.faceContains(f, lerp(a, b, t), false))
                        return true;
            }
            return false;
        }
    }

    Selection selectionOf(const Mesh::Change& change)
    {
        Selection all;
        for (const Id e : change.edges)
            all.insert({Entity::Kind::Edge, e});
        for (const Id f : change.faces)
            all.insert({Entity::Kind::Face, f});
        return all;
    }

    Box boundsOf(const Document& document, const Selection& entities, const Transform& axes)
    {
        const Definition& d = document.activeContent();
        const Transform inverse = axes.inverse();
        Box box;
        for (const Id v : verticesOf(d.mesh, entities))
            box.add(inverse.point(d.mesh.position(v)));
        for (const Entity& e : entities)
            switch (e.kind)
            {
            case Entity::Kind::Instance:
                if (d.instances.has(e.id))
                {
                    // Exact where the instance is turned like the axes; the box of its box elsewhere.
                    const Instance& instance = d.instances[e.id];
                    const Box inner = document.model().bounds(instance.definition);
                    if (!inner.isEmpty())
                        for (const Vec3 c : inner.corners())
                            box.add(inverse.point(instance.at.point(c)));
                }
                break;
            case Entity::Kind::Guide:
                if (d.guides.has(e.id))
                {
                    box.add(inverse.point(d.guides[e.id].point));
                    if (d.guides[e.id].from)
                        box.add(inverse.point(*d.guides[e.id].from));
                }
                break;
            case Entity::Kind::Note:
                if (d.notes.has(e.id) && !d.notes[e.id].onScreen)
                    box.add(inverse.point(d.notes[e.id].anchor));
                break;
            case Entity::Kind::Dimension:
                if (d.dimensions.has(e.id))
                {
                    box.add(inverse.point(d.dimensions[e.id].a));
                    box.add(inverse.point(d.dimensions[e.id].b));
                }
                break;
            case Entity::Kind::Section:
                if (d.sections.has(e.id))
                {
                    const Section& section = d.sections[e.id];
                    const PlaneFrame frame(section.plane);
                    for (const double u : {-0.5, 0.5})
                        for (const double v : {-0.5, 0.5})
                            box.add(inverse.point(section.center + (frame.u * u + frame.v * v) * section.size));
                }
                break;
            default: break;
            }
        return box;
    }

    std::vector<Vec3> bendingDirections(const Mesh& mesh, const Selection& entities)
    {
        const std::set<Id> moving = verticesOf(mesh, entities);
        std::vector<Vec3> all;
        if (moving.empty())
            return all;
        // Points that make up at most a line: its direction, or nothing for a single point. No value for more than a line.
        const auto lineOf = [](const std::vector<Vec3>& points) -> std::optional<Vec3> {
            Vec3 way;
            for (const Vec3 p : points)
                if (length(p - points.front()) > length(way))
                    way = p - points.front();
            if (length(way) <= TOLERANCE)
                return Vec3{};
            way = normalized(way);
            const bool straight = std::ranges::all_of(points, [&](Vec3 p) { return length(cross(p - points.front(), way)) <= TOLERANCE; });
            return straight ? std::optional(way) : std::nullopt;
        };
        std::vector<Vec3> goes, stays;
        for (const Id f : mesh.faces.ids())
        {
            const Face& face = mesh.faces[f];
            goes.clear();
            stays.clear();
            const auto sort = [&](const Loop& loop) {
                for (const Id v : loop)
                    (moving.contains(v) ? goes : stays).push_back(mesh.position(v));
            };
            sort(face.outer);
            std::ranges::for_each(face.holes, sort);
            if (goes.empty() || stays.empty())
                continue;
            // Through a line and a point, or through two parallel lines, there is always a plane.
            if (const auto a = lineOf(goes), b = lineOf(stays); a && b && (*a == Vec3{} || *b == Vec3{} || parallel(*a, *b, 1e-6)))
                continue;
            Vec3 normal = face.plane.normal;
            for (const Vec3 n : all)
                normal = normal - n * dot(normal, n);
            if (length(normal) < 1e-4)
                continue;
            all.push_back(normalized(normal));
            if (all.size() == 3)
                break;
        }
        return all;
    }

    void transformEntities(Document& document, const Selection& entities, const Transform& by)
    {
        Definition& d = document.active();
        // Texts and dimensions by themselves are moved away from what they belong to, and still belong to it.
        if (by == Transform::translation(by.t) && std::ranges::all_of(entities, [](const Entity& e) { return e.kind == Entity::Kind::Note || e.kind == Entity::Kind::Dimension; }))
        {
            for (const Entity& e : entities)
                if (e.kind == Entity::Kind::Note && d.notes.has(e.id))
                    d.notes[e.id] = slid(d.notes[e.id], by.t);
                else if (e.kind == Entity::Kind::Dimension && d.dimensions.has(e.id))
                    d.dimensions[e.id] = slid(d.dimensions[e.id], by.t);
            return;
        }
        Mesh& mesh = d.mesh;
        const std::set<Id> vertices = verticesOf(mesh, entities);
        if (!d.dimensions.empty() || !d.notes.empty())
        {
            std::map<Id, bool> round;
            for (const Id e : mesh.edges.ids())
                if (const Edge& edge = mesh.edges[e]; edge.curve != NONE)
                {
                    const auto at = round.try_emplace(edge.curve, true).first;
                    at->second = at->second && vertices.contains(edge.a) && vertices.contains(edge.b);
                }
            std::vector<Vec3> centers;
            for (const auto& [c, whole] : round)
                if (whole && mesh.curves.has(c))
                    centers.push_back(mesh.curves[c].center);
            const auto goes = [&](Vec3 p) {
                if (const Id v = mesh.findVertex(p); v != NONE)
                    return vertices.contains(v);
                return anyOf(mesh.edges.ids(), [&](Id e) { return vertices.contains(mesh.edges[e].a) && vertices.contains(mesh.edges[e].b) && isOnEdge(mesh.position(mesh.edges[e].a), mesh.position(mesh.edges[e].b), p); }) ||
                       anyOf(mesh.faces.ids(), [&](Id f) { return std::ranges::all_of(mesh.faces[f].outer, [&](Id v) { return vertices.contains(v); }) && mesh.faces[f].plane.contains(p) && mesh.faceContains(f, p); }) ||
                       std::ranges::any_of(entities, [&](const Entity& e) { return e.kind == Entity::Kind::Instance && d.instances.has(e.id) && !d.instances[e.id].locked && isOn(document.model(), d.instances[e.id].definition, d.instances[e.id].at.inverse().point(p)); });
            };
            takeAlong(d, entities, by, goes, centers);
        }
        if (!vertices.empty())
        {
            const auto whole = [&](const Loop& loop) { return std::ranges::all_of(loop, [&](Id v) { return vertices.contains(v); }); };
            std::set<Id> carried;
            for (const Id f : mesh.faces.ids())
                if (whole(mesh.faces[f].outer))
                    carried.insert(f);
            for (const Id i : stuckTo(document.model(), d, carried))
                if (!entities.contains({Entity::Kind::Instance, i}) && !d.instances[i].locked)
                    d.instances[i].at = by * d.instances[i].at;
            std::set<Id> turned;
            if (by.isMirrored())
                for (const Id f : mesh.faces.ids())
                    if (Face& face = mesh.faces[f]; whole(face.outer))
                    {
                        // The front stays the front.
                        std::ranges::reverse(face.outer);
                        for (auto& hole : face.holes)
                            std::ranges::reverse(hole);
                        turned.insert(f);
                    }
            // A circle that moves as a whole stays one.
            std::map<Id, bool> curves;
            for (const Id e : mesh.edges.ids())
                if (const Edge& edge = mesh.edges[e]; edge.curve != NONE)
                {
                    const auto at = curves.try_emplace(edge.curve, true).first;
                    at->second = at->second && vertices.contains(edge.a) && vertices.contains(edge.b);
                }
            for (const auto& [c, all] : curves)
                if (all && mesh.curves.has(c) && isUniform(by))
                {
                    Curve& curve = mesh.curves[c];
                    curve.center = by.point(curve.center);
                    curve.normal = by.normal(curve.normal);
                    curve.radius *= length(by.x);
                }
            std::map<Id, Vec3> to;
            for (const Id v : vertices)
                to.emplace(v, by.point(mesh.position(v)));
            mesh.moveVertices(to, turned);
        }
        for (const Entity& e : entities)
            switch (e.kind)
            {
            case Entity::Kind::Instance:
                if (d.instances.has(e.id) && !d.instances[e.id].locked)
                    d.instances[e.id].at = by * d.instances[e.id].at;
                break;
            case Entity::Kind::Guide:
                if (d.guides.has(e.id))
                    d.guides[e.id] = moved(d.guides[e.id], by);
                break;
            case Entity::Kind::Note:
                if (d.notes.has(e.id))
                    d.notes[e.id] = moved(d.notes[e.id], by);
                break;
            case Entity::Kind::Dimension:
                if (d.dimensions.has(e.id))
                    d.dimensions[e.id] = moved(d.dimensions[e.id], by);
                break;
            case Entity::Kind::Section:
                if (d.sections.has(e.id))
                    d.sections[e.id] = moved(d.sections[e.id], by);
                break;
            default: break;
            }
    }

    std::pair<std::vector<Id>, bool> verticesAlong(const Mesh& mesh, Id curve)
    {
        std::map<Id, std::vector<Id>> next;
        std::size_t count = 0;
        for (const Id e : mesh.edges.ids())
            if (mesh.edges[e].curve == curve)
            {
                next[mesh.edges[e].a].push_back(mesh.edges[e].b);
                next[mesh.edges[e].b].push_back(mesh.edges[e].a);
                ++count;
            }
        if (next.empty())
            return {};
        const auto end = std::ranges::find_if(next, [](const auto& one) { return one.second.size() == 1; });
        const bool closed = end == next.end();
        std::vector<Id> order{closed ? next.begin()->first : end->first};
        Id before = NONE;
        while (true)
        {
            const auto& ways = next[order.back()];
            const auto way = std::ranges::find_if(ways, [&](Id v) { return v != before; });
            if (ways.size() > 2 || way == ways.end() || *way == order.front())
                break;
            before = order.back();
            order.push_back(*way);
        }
        if (order.size() != count + (closed ? 0 : 1))
            return {};
        return {order, closed};
    }

    namespace
    {
        /// Where everything goes when a vertex is pulled somewhere.
        struct Pulled
        {
            std::map<Id, Vec3> to;
            std::map<Id, Curve> curves;
        };

        /// The transformation that keeps a point and brings another one elsewhere, without changing any shape.
        Transform turnedAndScaled(Vec3 fixed, Vec3 from, Vec3 to)
        {
            const Vec3 a = from - fixed, b = to - fixed;
            Vec3 axis = cross(a, b);
            if (length(axis) <= 1e-9 * length(a) * length(b))
                axis = anyPerpendicular(normalized(a));
            const double scale = length(b) / length(a);
            return Transform::scaling(fixed, {scale, scale, scale}) * Transform::rotation(fixed, normalized(axis), std::atan2(length(cross(a, b)), dot(a, b)));
        }

        std::optional<Pulled> pulled(const Mesh& mesh, Id vertex, Vec3 to)
        {
            Pulled all;
            const Vec3 from = mesh.position(vertex);
            std::set<Id> curves;
            for (const Id e : mesh.vertices[vertex].edges)
                if (mesh.edges[e].curve != NONE && mesh.curves.has(mesh.edges[e].curve))
                    curves.insert(mesh.edges[e].curve);
            all.to[vertex] = to;
            for (const Id c : curves)
            {
                const auto [order, closed] = verticesAlong(mesh, c);
                const std::size_t count = order.size(), at = static_cast<std::size_t>(std::ranges::find(order, vertex) - order.begin());
                Curve curve = mesh.curves[c];
                if (count < 3 || at == count)
                    return std::nullopt;
                const bool isRound = curve.kind != Curve::Kind::Freehand && std::ranges::all_of(order, [&](Id v) { return std::abs(distance(mesh.position(v), curve.center) - curve.radius) <= TOLERANCE; });
                if (closed)
                {
                    const bool isGrip = curve.kind == Curve::Kind::Polygon || (curve.kind == Curve::Kind::Circle && (count % 4 == 0 ? at % (count / 4) == 0 : at == 0));
                    if (!isRound || !isGrip || curves.size() > 1)
                        return std::nullopt;
                    // Only what goes along the radius counts.
                    const Vec3 arm = from - curve.center;
                    const double times = dot(to - curve.center, arm) / dot(arm, arm);
                    if (!(times * curve.radius > 10 * TOLERANCE))
                        return Pulled{{{vertex, from}}, {}};
                    for (const Id v : order)
                        all.to[v] = curve.center + (mesh.position(v) - curve.center) * times;
                    curve.radius *= times;
                }
                else if (at == 0 || at + 1 == count)
                {
                    const Vec3 fixed = mesh.position(at == 0 ? order.back() : order.front());
                    if (same(fixed, from) || same(fixed, to, 10 * TOLERANCE))
                        return Pulled{{{vertex, from}}, {}};
                    const Transform by = turnedAndScaled(fixed, from, to);
                    for (const Id v : order)
                        if (v != vertex)
                            all.to[v] = by.point(mesh.position(v));
                    curve.center = by.point(curve.center);
                    curve.normal = normalized(by.vector(curve.normal));
                    curve.radius *= length(by.x);
                }
                else if (isRound && curve.kind == Curve::Kind::Arc && count % 2 == 1 && at == count / 2 && curves.size() == 1)
                {
                    const Vec3 a = mesh.position(order.front()), b = mesh.position(order.back()), middle = lerp(a, b, 0.5), way = normalized(from - middle);
                    const double half = distance(a, b) / 2, wanted = dot(to - middle, way);
                    // Almost straight is the least: a straight line would have no center.
                    const double bulge = std::abs(wanted) > 10 * TOLERANCE ? wanted : wanted < 0 ? -10 * TOLERANCE : 10 * TOLERANCE;
                    if (way == Vec3{} || half <= 100 * TOLERANCE)
                        return Pulled{{{vertex, from}}, {}};
                    curve.radius = (half * half + bulge * bulge) / (2 * std::abs(bulge));
                    curve.center = middle + way * (bulge - (bulge > 0 ? curve.radius : -curve.radius));
                    const double whole = 4 * std::atan(std::abs(bulge) / half); // from one end to the other
                    const Vec3 top = middle + way * bulge - curve.center, side = normalized(b - a) * curve.radius;
                    for (std::size_t i = 1; i + 1 < count; ++i)
                    {
                        const double angle = whole * (static_cast<double>(i) / static_cast<double>(count - 1) - 0.5);
                        all.to[order[i]] = curve.center + top * std::cos(angle) + side * std::sin(angle);
                    }
                }
                else
                    return std::nullopt;
                all.curves[c] = curve;
            }
            return all;
        }
    }

    bool canPull(const Mesh& mesh, Id vertex) { return mesh.vertices.has(vertex) && pulled(mesh, vertex, mesh.position(vertex)).has_value(); }

    void refit(Definition& definition, const Curve& before, const Curve& now, const std::function<Vec3(Vec3)>& carried)
    {
        for (const Id n : definition.dimensions.ids())
        {
            Dimension& one = definition.dimensions[n];
            if (one.kind == Dimension::Kind::Linear || !same(one.center(), before.center) || std::abs(distance(one.b, one.center()) - before.radius) > TOLERANCE)
                continue;
            const Vec3 was = normalized(one.b - before.center), out = normalized(carried(one.b) - now.center);
            if (out == Vec3{})
                continue;
            // The text stays as far outside or inside.
            const double away = dot(one.offset, was);
            one.offset = one.offset - was * away + out * away;
            one.b = now.center + out * now.radius;
            one.a = one.kind == Dimension::Kind::Diameter ? now.center * 2 - one.b : now.center;
        }
    }

    Selection pull(Document& document, Id vertex, Vec3 to)
    {
        Definition& d = document.active();
        const auto all = d.mesh.vertices.has(vertex) ? pulled(d.mesh, vertex, to) : std::nullopt;
        if (!all)
            return {};
        const auto next = [&](Id v) {
            const auto one = all->to.find(v);
            return one == all->to.end() ? d.mesh.position(v) : one->second;
        };
        Selection hanging;
        for (const auto& [v, p] : all->to)
            for (const Id e : d.mesh.vertices[v].edges)
                hanging.insert({Entity::Kind::Edge, e});
        // What is on an edge stays on it, as far along as before.
        const auto carried = [&](Vec3 p, Id curve = NONE) {
            double nearest = curve == NONE ? TOLERANCE : std::numeric_limits<double>::infinity();
            Vec3 place = p;
            for (const Entity& e : hanging)
            {
                if (curve != NONE && d.mesh.edges[e.id].curve != curve)
                    continue;
                const auto [from, end] = d.mesh.ends(e.id);
                const double along = nearestOnSegment(from, end, p), away = distance(lerp(from, end, along), p);
                if (away >= nearest)
                    continue;
                nearest = away;
                place = lerp(next(d.mesh.edges[e.id].a), next(d.mesh.edges[e.id].b), along);
            }
            return place;
        };
        for (const Id n : d.dimensions.ids())
        {
            Dimension& one = d.dimensions[n];
            if (one.kind != Dimension::Kind::Linear)
                continue;
            const Vec3 start = carried(one.a), end = carried(one.b);
            if (start == one.a && end == one.b)
                continue;
            one.a = start;
            one.b = end;
            squareUp(one);
        }
        for (const auto& [c, curve] : all->curves)
            refit(d, d.mesh.curves[c], curve, [&, c = c](Vec3 p) { return carried(p, c); });
        for (const Id n : d.notes.ids())
            if (!d.notes[n].onScreen)
                d.notes[n].anchor = carried(d.notes[n].anchor);
        for (const auto& [c, curve] : all->curves)
            d.mesh.curves[c] = curve;
        d.mesh.moveVertices(all->to);
        return hanging;
    }

    Id pushPull(Document& document, Id face, double by, bool keepStart)
    {
        Definition& d = document.active();
        const Transform way = Transform::translation(d.mesh.faces[face].plane.normal * by);
        for (const Id i : stuckTo(document.model(), d, {face}))
            if (!d.instances[i].locked)
                d.instances[i].at = way * d.instances[i].at;
        if (d.dimensions.empty() && d.notes.empty())
            return d.mesh.pushPull(face, by, keepStart);
        // What is on the face goes with it, but for corners and edges that are still there afterwards.
        const Mesh before = d.mesh;
        const Id made = d.mesh.pushPull(face, by, keepStart);
        const auto isEdge = [](const Mesh& mesh, Vec3 p) {
            return anyOf(mesh.edges.ids(), [&](Id e) { return isOnEdge(mesh.position(mesh.edges[e].a), mesh.position(mesh.edges[e].b), p); });
        };
        std::vector<Vec3> centers;
        for (const Id e : before.faceEdges(face))
            if (const Id c = before.edges[e].curve; c != NONE && before.curves.has(c) && d.mesh.findVertex(before.position(before.edges[e].a)) == NONE)
                centers.push_back(before.curves[c].center);
        takeAlong(d, {}, way, [&](Vec3 p) { return before.faces[face].plane.contains(p) && before.faceContains(face, p) && (before.findVertex(p) != NONE ? d.mesh.findVertex(p) == NONE : !isEdge(before, p) || !isEdge(d.mesh, p)); }, centers);
        return made;
    }

    Selection copyEntities(Document& document, const Selection& entities, const Transform& by)
    {
        Definition& d = document.active();
        std::set<Id> edges, faces;
        Selection result;
        for (const Entity& e : entities)
            switch (e.kind)
            {
            case Entity::Kind::Edge:
                if (d.mesh.edges.has(e.id))
                    edges.insert(e.id);
                break;
            case Entity::Kind::Face:
                if (d.mesh.faces.has(e.id))
                    faces.insert(e.id);
                break;
            case Entity::Kind::Instance:
                if (d.instances.has(e.id))
                {
                    Instance copy = d.instances[e.id];
                    copy.at = by * copy.at;
                    copy.locked = false;
                    if (document.model().definition(copy.definition).kind == Definition::Kind::Group)
                        copy.definition = Importer(document.change(), document.model()).definition(copy.definition);
                    result.insert({e.kind, d.instances.add(std::move(copy))});
                }
                break;
            case Entity::Kind::Guide:
                if (d.guides.has(e.id))
                    result.insert({e.kind, d.guides.add(moved(d.guides[e.id], by))});
                break;
            case Entity::Kind::Note:
                if (d.notes.has(e.id))
                    result.insert({e.kind, d.notes.add(moved(d.notes[e.id], by))});
                break;
            case Entity::Kind::Dimension:
                if (d.dimensions.has(e.id))
                    result.insert({e.kind, d.dimensions.add(moved(d.dimensions[e.id], by))});
                break;
            case Entity::Kind::Section:
                if (d.sections.has(e.id))
                {
                    Section copy = moved(d.sections[e.id], by);
                    copy.active = false;
                    result.insert({e.kind, d.sections.add(std::move(copy))});
                }
                break;
            }
        if (!edges.empty() || !faces.empty())
            result.merge(selectionOf(d.mesh.insert(d.mesh.extract(edges, faces), by)));
        return result;
    }

    Selection settle(Document& document, const Selection& entities)
    {
        Mesh& mesh = document.active().mesh;
        std::set<Id> edges;
        Selection result;
        for (const Entity& e : entities)
        {
            if (e.kind == Entity::Kind::Edge && mesh.edges.has(e.id))
                edges.insert(e.id);
            else if (e.kind == Entity::Kind::Face && mesh.faces.has(e.id))
                for (const Id side : mesh.faceEdges(e.id))
                    edges.insert(side);
            if (document.exists(e))
                result.insert(e);
        }
        std::vector<std::pair<Vec3, Vec3>> lines;
        std::vector<Id> met;
        for (const Id e : edges)
            if (hasMet(mesh, e))
                met.push_back(e);
        if (met.empty())
            return result;
        const bool withFaces = std::ranges::any_of(entities, [](const Entity& e) { return e.kind == Entity::Kind::Face; });
        for (const Id e : edges)
            lines.push_back(mesh.ends(e));
        Mesh::Drawing drawing;
        drawing.makeFaces = false;
        const auto drawn = mesh.addLines(lines, drawing).edges;
        const std::set<Id> along(drawn.begin(), drawn.end());
        result.clear();
        for (const Entity& e : entities)
            if (document.exists(e))
                result.insert(e);
        for (const Id e : along)
            if (mesh.edges.has(e))
                result.insert({Entity::Kind::Edge, e});
        if (withFaces)
            for (const Id f : mesh.faces.ids())
                if (std::ranges::all_of(mesh.loopEdges(mesh.faces[f].outer), [&](Id e) { return along.contains(e); }))
                    result.insert({Entity::Kind::Face, f});
        return result;
    }
}
