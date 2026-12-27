// SPDX-License-Identifier: MIT
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

#include "core/Edit.hpp"
#include "core/Commands.hpp"
#include "core/Openings.hpp"

/// What the menus offer for faces, edges and curves that are selected.
namespace sketch::commands
{
    namespace
    {
        std::set<Id> curvesOf(const Document& document)
        {
            const Mesh& mesh = document.activeContent().mesh;
            std::set<Id> curves;
            for (const Id e : document.selected(Entity::Kind::Edge))
                if (const Id curve = mesh.edges[e].curve; curve != NONE && mesh.curves.has(curve))
                    curves.insert(curve);
            return curves;
        }
        double areaOf(const Model& model, const Definition& d, Id face, const Transform& at)
        {
            // Scaled groups stretch an area by how much their transformation stretches its plane.
            const Plane& plane = d.mesh.faces[face].plane;
            const PlaneFrame frame(plane);
            return sketch::areaOf(model, d, face) * length(cross(at.vector(frame.u), at.vector(frame.v)));
        }
    }

    namespace
    {
        bool isScaled(const Transform& t) { return std::ranges::any_of(std::array{t.x, t.y, t.z}, [](Vec3 v) { return std::abs(length(v) - 1) > 1e-9; }); }
        bool isSkewed(const Transform& t)
        {
            const Vec3 x = normalized(t.x), y = normalized(t.y), z = normalized(t.z);
            return std::max({std::abs(dot(x, y)), std::abs(dot(y, z)), std::abs(dot(x, z))}) > 1e-9;
        }
        std::set<Id> free(const Document& document, bool (*which)(const Transform&))
        {
            std::set<Id> some;
            for (const Id i : document.selected(Entity::Kind::Instance))
                if (const Instance& one = document.activeContent().instances[i]; !one.locked && which(one.at))
                    some.insert(i);
            return some;
        }
    }

    bool canResetScale(const Document& document) { return !free(document, isScaled).empty(); }
    bool canResetSkew(const Document& document) { return !free(document, isSkewed).empty(); }

    void resetScale(Document& document)
    {
        if (const std::set<Id> some = free(document, isScaled); !some.empty())
            change(document, "Reset Scale", [&](Model&) {
                for (const Id i : some)
                {
                    Transform& at = document.active().instances[i].at;
                    at = {normalized(at.x), normalized(at.y), normalized(at.z), at.t};
                }
            });
    }

    void resetSkew(Document& document)
    {
        if (const std::set<Id> some = free(document, isSkewed); !some.empty())
            change(document, "Reset Skew", [&](Model&) {
                for (const Id i : some)
                {
                    Transform& at = document.active().instances[i].at;
                    const Transform straight = rigid(at);
                    at = {straight.x * length(at.x), straight.y * length(at.y), straight.z * length(at.z), at.t};
                }
            });
    }

    Selection extended(const Document& document, Reach how)
    {
        const Definition& d = document.activeContent();
        const Mesh& mesh = d.mesh;
        Selection all = document.selection();
        const std::set<Id> edges = document.selected(Entity::Kind::Edge), faces = document.selected(Entity::Kind::Face), instances = document.selected(Entity::Kind::Instance);
        switch (how)
        {
        case Reach::BoundingEdges:
            for (const Id f : faces)
                for (const Id e : mesh.faceEdges(f))
                    all.insert({Entity::Kind::Edge, e});
            break;
        case Reach::ConnectedFaces:
        {
            std::set<Id> borders = edges;
            for (const Id f : faces)
                for (const Id e : mesh.faceEdges(f))
                    borders.insert(e);
            for (const Id e : borders)
                for (const Id f : mesh.edges[e].faces)
                    all.insert({Entity::Kind::Face, f});
            break;
        }
        case Reach::AllConnected:
        {
            std::set<Id> e = edges, f = faces;
            mesh.connected(e, f);
            for (const Id one : e)
                all.insert({Entity::Kind::Edge, one});
            for (const Id one : f)
                all.insert({Entity::Kind::Face, one});
            break;
        }
        case Reach::SameLayer:
        {
            std::set<Id> layers;
            for (const Id e : edges)
                layers.insert(mesh.edges[e].layer);
            for (const Id f : faces)
                layers.insert(mesh.faces[f].look.layer);
            for (const Id i : instances)
                layers.insert(d.instances[i].layer);
            for (const Id e : mesh.edges.ids())
                if (!mesh.edges[e].hidden && !mesh.edges[e].soft && layers.contains(mesh.edges[e].layer))
                    all.insert({Entity::Kind::Edge, e});
            for (const Id f : mesh.faces.ids())
                if (!mesh.faces[f].look.hidden && layers.contains(mesh.faces[f].look.layer))
                    all.insert({Entity::Kind::Face, f});
            for (const Id i : d.instances.ids())
                if (!d.instances[i].hidden && layers.contains(d.instances[i].layer))
                    all.insert({Entity::Kind::Instance, i});
            break;
        }
        case Reach::SameMaterial:
        {
            // Of a face the front is meant, as that is what one looks at.
            std::set<Id> fronts, others;
            for (const Id f : faces)
                fronts.insert(mesh.faces[f].look.front);
            for (const Id e : edges)
                others.insert(mesh.edges[e].material);
            for (const Id f : mesh.faces.ids())
                if (!mesh.faces[f].look.hidden && fronts.contains(mesh.faces[f].look.front))
                    all.insert({Entity::Kind::Face, f});
            if (faces.empty())
                for (const Id e : mesh.edges.ids())
                    if (!mesh.edges[e].hidden && !mesh.edges[e].soft && others.contains(mesh.edges[e].material))
                        all.insert({Entity::Kind::Edge, e});
            break;
        }
        }
        return all;
    }

    double areaOfSelection(const Document& document)
    {
        double sum = 0;
        for (const Id f : document.selected(Entity::Kind::Face))
            sum += areaOf(document.model(), document.activeContent(), f, document.activeTransform());
        return sum;
    }

    double areaOnLayer(const Document& document, Id layer)
    {
        const Model& model = document.model();
        double sum = 0;
        const auto visit = [&](const auto& self, Id definition, const Transform& at) -> void {
            const Definition& d = model.definition(definition);
            for (const Id f : d.mesh.faces.ids())
                if (d.mesh.faces[f].look.layer == layer)
                    sum += areaOf(model, d, f, at);
            for (const Id i : d.instances.ids())
                self(self, d.instances[i].definition, at * d.instances[i].at);
        };
        visit(visit, Model::ROOT, {});
        return sum;
    }

    void divide(Document& document, int parts)
    {
        const std::set<Id> edges = document.selected(Entity::Kind::Edge);
        if (edges.empty() || parts < 2)
            return;
        Selection made;
        change(document, "Divide", [&](Model&) {
            Mesh& mesh = document.mesh();
            for (const Id e : edges)
            {
                mesh.edges[e].curve = NONE;
                const auto [a, b] = mesh.ends(e);
                const Id end = mesh.edges[e].b;
                Id rest = e;
                made.insert({Entity::Kind::Edge, e});
                for (int i = 1; i < parts; ++i)
                {
                    const Id middle = mesh.splitEdge(rest, lerp(a, b, static_cast<double>(i) / parts));
                    // An edge that is too short for so many parts gets fewer.
                    if (const Id next = mesh.findEdge(middle, end); next != NONE)
                        rest = next;
                    else
                        break;
                    made.insert({Entity::Kind::Edge, rest});
                }
            }
        });
        document.select(made);
    }

    void explodeCurves(Document& document)
    {
        const std::set<Id> curves = curvesOf(document);
        if (curves.empty())
            return;
        change(document, "Explode Curve", [&](Model&) {
            Mesh& mesh = document.mesh();
            for (const Id e : mesh.edges.ids())
                if (curves.contains(mesh.edges[e].curve))
                    mesh.edges[e].curve = NONE;
            for (const Id curve : curves)
                mesh.curves.remove(curve);
        });
    }

    void setSoft(Document& document, bool soft)
    {
        const std::set<Id> edges = document.selected(Entity::Kind::Edge);
        if (edges.empty())
            return;
        change(document, soft ? "Soften" : "Unsoften", [&](Model&) {
            for (const Id e : edges)
                document.mesh().edges[e].soft = document.mesh().edges[e].smooth = soft;
        });
        // A soft edge is not seen, and what is not seen is not selected.
        if (soft && !document.model().style.showHidden)
        {
            Selection rest = document.selection();
            std::erase_if(rest, [](const Entity& entity) { return entity.kind == Entity::Kind::Edge; });
            document.select(rest);
        }
    }

    bool canReshape(const Document& document, Id curve)
    {
        const Mesh& mesh = document.activeContent().mesh;
        if (!mesh.curves.has(curve) || mesh.curves[curve].kind == Curve::Kind::Freehand || !(mesh.curves[curve].radius > 0))
            return false;
        const auto [points, closed] = verticesAlong(mesh, curve);
        if (points.size() < 3 || closed != (mesh.curves[curve].kind != Curve::Kind::Arc))
            return false;
        for (std::size_t i = 0; i < points.size(); ++i)
            if ((closed || (i != 0 && i + 1 != points.size())) && mesh.vertices[points[i]].edges.size() != 2)
                return false; // something is joined to it
        if (!closed)
            for (const Id e : mesh.edges.ids())
                if (mesh.edges[e].curve == curve && !mesh.edges[e].faces.empty())
                    return false;
        return true;
    }

    bool reshape(Document& document, Id curve, double radius, int segments)
    {
        if (!canReshape(document, curve) || !(radius > TOLERANCE) || segments > 999)
            return false;
        const Mesh& before = document.activeContent().mesh;
        const auto [order, closed] = verticesAlong(before, curve);
        if (segments < (closed ? 3 : 1))
            return false;
        Curve shape = before.curves[curve];
        const auto place = [&](Id v) { return before.vertices[v].position; };
        const Vec3 u = place(order[0]) - shape.center;
        // The angle of one segment, and the way it goes around.
        const Vec3 turn = cross(u, place(order[1]) - shape.center);
        const double step = std::atan2(length(turn), dot(u, place(order[1]) - shape.center));
        const Vec3 axis = normalized(turn);
        if (axis == Vec3{})
            return false;
        shape.segments = segments;
        double whole = closed ? 2 * std::numbers::pi : step * static_cast<double>(order.size() - 1);
        Vec3 start = u;
        if (!closed && std::abs(radius - shape.radius) > TOLERANCE)
        {
            const Vec3 a = place(order.front()), b = place(order.back());
            const double half = distance(a, b) / 2;
            if (radius < half - TOLERANCE || half < TOLERANCE)
                return false;
            const bool isMore = whole > std::numbers::pi + 1e-9;
            const double away = std::sqrt(std::max(0.0, radius * radius - half * half)), lesser = 2 * std::asin(std::min(1.0, half / radius));
            shape.center = lerp(a, b, 0.5) + normalized(cross(axis, b - a)) * (isMore ? -away : away);
            whole = isMore ? 2 * std::numbers::pi - lesser : lesser;
            start = a - shape.center;
        }
        shape.radius = radius;
        std::vector<Vec3> points;
        for (int i = 0; i < segments + (closed ? 0 : 1); ++i)
            points.push_back(shape.center + Transform::rotation({}, axis, whole * i / segments).vector(start) * (shape.radius / length(start)));
        if (!closed)
        {
            points.front() = place(order.front());
            points.back() = place(order.back());
        }

        std::vector<Id> old;
        for (const Id e : before.edges.ids())
            if (before.edges[e].curve == curve)
                old.push_back(e);
        const Edge look = before.edges[old.front()];
        const auto isInside = [](const Mesh& mesh, Id face, std::size_t corners) { return mesh.faces[face].outer.size() == corners; };
        // What the faces on both sides look like, and where their fronts are.
        std::optional<std::pair<FaceLook, Vec3>> inside, outside;
        for (const Id f : look.faces)
            (isInside(before, f, old.size()) && !inside ? inside : outside) = std::pair{before.faces[f].look, before.faces[f].plane.normal};
        Selection made;
        const auto work = [&](Model&) {
            Mesh& mesh = document.mesh();
            refit(document.active(), mesh.curves[curve], shape, [](Vec3 p) { return p; });
            mesh.erase(old, {});
            if (mesh.curves.has(curve))
                mesh.curves.remove(curve);
            Mesh::Drawing drawing;
            drawing.makeFaces = inside.has_value();
            drawing.layer = look.layer;
            drawing.curve = mesh.curves.add(shape);
            const auto done = mesh.addPath(points, closed, drawing);
            for (const Id e : done.edges)
            {
                Edge& edge = mesh.edges[e];
                edge.material = look.material;
                edge.soft = look.soft;
                edge.smooth = look.smooth;
                made.insert({Entity::Kind::Edge, e});
            }
            if (!inside || done.edges.empty())
                return;
            const std::vector<Id> around = mesh.edges[done.edges.front()].faces;
            for (const Id f : around)
                if (const auto& was = isInside(mesh, f, points.size()) ? inside : outside)
                {
                    if (dot(mesh.faces[f].plane.normal, was->second) < 0)
                        mesh.reverse(f);
                    mesh.faces[f].look = was->first;
                }
        };
        if (document.isRunning())
            work(document.change()); // as a part of something greater
        else
            change(document, "Change Curve", work);
        document.select(made);
        return true;
    }

    bool canStretch(const Document& document, Id edge)
    {
        const Mesh& mesh = document.activeContent().mesh;
        if (!mesh.edges.has(edge) || mesh.edges[edge].curve != NONE || !mesh.edges[edge].faces.empty())
            return false;
        return mesh.vertices[mesh.edges[edge].a].edges.size() == 1 || mesh.vertices[mesh.edges[edge].b].edges.size() == 1;
    }

    bool stretch(Document& document, Id edge, double length)
    {
        if (!canStretch(document, edge) || !(length > 10 * TOLERANCE))
            return false;
        const Mesh& mesh = document.activeContent().mesh;
        const bool isSecond = mesh.vertices[mesh.edges[edge].b].edges.size() == 1;
        const Id free = isSecond ? mesh.edges[edge].b : mesh.edges[edge].a;
        const Vec3 from = mesh.position(isSecond ? mesh.edges[edge].a : mesh.edges[edge].b);
        const Vec3 to = from + normalized(mesh.position(free) - from) * length;
        if (distance(to, mesh.position(free)) <= TOLERANCE)
            return true;
        Selection now;
        change(document, "Change Length", [&](Model&) { now = settle(document, pull(document, free, to)); });
        document.select(now);
        return true;
    }

    double lengthOf(const Mesh& mesh, const std::set<Id>& edges)
    {
        double sum = 0;
        for (const Id e : edges)
        {
            const double straight = mesh.edgeLength(e);
            sum += straight;
            const Id c = mesh.edges[e].curve;
            if (c == NONE || !mesh.curves.has(c) || (mesh.curves[c].kind != Curve::Kind::Circle && mesh.curves[c].kind != Curve::Kind::Arc))
                continue;
            const Curve& curve = mesh.curves[c];
            const auto [a, b] = mesh.ends(e);
            if (std::abs(distance(a, curve.center) - curve.radius) < 10 * TOLERANCE && std::abs(distance(b, curve.center) - curve.radius) < 10 * TOLERANCE && straight < 2 * curve.radius)
                sum += 2 * curve.radius * std::asin(straight / 2 / curve.radius) - straight;
        }
        return sum;
    }

    namespace
    {
        /// The one curve or the one edge that is selected, and nothing else.
        std::pair<Id, Id> lineOf(const Document& document)
        {
            const Mesh& mesh = document.activeContent().mesh;
            const std::set<Id> edges = document.selected(Entity::Kind::Edge);
            if (edges.empty() || edges.size() != document.selection().size())
                return {NONE, NONE};
            const Id curve = mesh.edges[*edges.begin()].curve;
            if (curve == NONE)
                return {NONE, edges.size() == 1 ? *edges.begin() : NONE};
            return {std::ranges::all_of(edges, [&](Id e) { return mesh.edges[e].curve == curve; }) ? curve : NONE, NONE};
        }
        /// Into how many segments a circle or an arc has to be made again, so that every part gets as many. 0: not at all
        int segmentsFor(const Document& document, Id curve, std::size_t edges, int parts)
        {
            const Curve::Kind kind = document.activeContent().mesh.curves[curve].kind;
            if ((kind != Curve::Kind::Arc && kind != Curve::Kind::Circle) || edges % static_cast<std::size_t>(parts) == 0 || !canReshape(document, curve))
                return 0;
            const int segments = parts * std::max(1, static_cast<int>(std::lround(static_cast<double>(edges) / parts)));
            return segments > 999 ? 0 : segments;
        }
    }

    std::optional<Division> divisionOf(const Document& document, int parts)
    {
        const auto [curve, edge] = lineOf(document);
        if ((curve == NONE && edge == NONE) || parts < 1)
            return std::nullopt;
        const Mesh& mesh = document.activeContent().mesh;
        Division division;
        bool closed = false;
        if (edge != NONE)
        {
            const auto [a, b] = mesh.ends(edge);
            division.path = {a, b};
        }
        else
        {
            const auto order = verticesAlong(mesh, curve);
            if (order.first.size() < 2)
                return std::nullopt;
            closed = order.second;
            for (const Id v : order.first)
                division.path.push_back(mesh.position(v));
            if (closed)
                division.path.push_back(division.path.front());
        }
        const auto& path = division.path;
        double whole = 0;
        for (std::size_t i = 1; i < path.size(); ++i)
            whole += distance(path[i - 1], path[i]);
        division.length = whole / parts;
        if (curve != NONE && segmentsFor(document, curve, path.size() - 1, parts) != 0)
        {
            const Curve& shape = mesh.curves[curve];
            const Vec3 u = path[0] - shape.center, way = path[1] - shape.center, turn = cross(u, way);
            const double angle = closed ? 2 * std::numbers::pi : std::atan2(length(turn), dot(u, way)) * static_cast<double>(path.size() - 1);
            for (int i = 0; i < parts; ++i)
                division.points.push_back(shape.center + Transform::rotation({}, normalized(turn), angle * i / parts).vector(u));
        }
        else
        {
            std::size_t next = 1;
            double before = 0;
            for (int i = 0; i < parts; ++i)
            {
                const double at = division.length * i;
                while (next + 1 < path.size() && before + distance(path[next - 1], path[next]) < at)
                {
                    before += distance(path[next - 1], path[next]);
                    ++next;
                }
                const double piece = distance(path[next - 1], path[next]);
                division.points.push_back(lerp(path[next - 1], path[next], piece > 0 ? std::clamp((at - before) / piece, 0.0, 1.0) : 0));
            }
        }
        if (!closed)
            division.points.push_back(path.back());
        return division;
    }

    bool divideLine(Document& document, int parts)
    {
        const auto division = divisionOf(document, parts);
        if (!division || parts < 2 || division->length <= 2 * TOLERANCE)
            return false;
        auto [curve, edge] = lineOf(document);
        Selection first;
        change(document, "Divide", [&](Model&) {
            if (edge != NONE)
            {
                Mesh& mesh = document.mesh();
                first.insert({Entity::Kind::Edge, edge});
                const Id end = mesh.edges[edge].b;
                for (std::size_t i = 1; i + 1 < division->points.size(); ++i)
                    edge = mesh.findEdge(mesh.splitEdge(edge, division->points[i]), end);
                return;
            }
            const Curve::Kind kind = document.activeContent().mesh.curves[curve].kind;
            const bool round = kind == Curve::Kind::Arc || kind == Curve::Kind::Circle;
            if (const int segments = segmentsFor(document, curve, division->path.size() - 1, parts); segments != 0)
                if (reshape(document, curve, document.activeContent().mesh.curves[curve].radius, segments))
                    curve = lineOf(document).first;
            Mesh& mesh = document.mesh();
            // Where a part ends within an edge.
            bool even = true;
            for (const Vec3 p : division->points)
                for (const Id e : mesh.edges.ids().list())
                    if (mesh.edges[e].curve == curve)
                        if (const auto [a, b] = mesh.ends(e); !same(a, p) && !same(b, p) && distance(p, lerp(a, b, nearestOnSegment(a, b, p))) <= TOLERANCE)
                        {
                            (void)mesh.splitEdge(e, p);
                            even = false;
                            break;
                        }
            const auto [order, closed] = verticesAlong(mesh, curve);
            const auto isEnd = [&](Id v) { return std::ranges::any_of(division->points, [&](Vec3 p) { return same(p, mesh.position(v)); }); };
            const std::size_t count = order.size(), begin = static_cast<std::size_t>(std::ranges::find_if(order, isEnd) - order.begin());
            std::vector<std::vector<Id>> pieces;
            for (std::size_t i = 0; i < count - (closed ? 0 : 1); ++i)
            {
                const Id from = order[(begin + i) % count], to = order[(begin + i + 1) % count];
                if (pieces.empty() || isEnd(from))
                    pieces.emplace_back();
                pieces.back().push_back(mesh.findEdge(from, to));
            }
            const Curve whole = mesh.curves[curve];
            for (const auto& piece : pieces)
            {
                Id own = NONE;
                if (piece.size() > 1)
                {
                    Curve part = whole;
                    part.kind = round && even ? Curve::Kind::Arc : Curve::Kind::Freehand;
                    part.segments = static_cast<int>(piece.size());
                    own = mesh.curves.add(part);
                }
                for (const Id e : piece)
                    mesh.edges[e].curve = own;
            }
            mesh.curves.remove(curve);
            for (const Id e : pieces.front())
                first.insert({Entity::Kind::Edge, e});
        });
        document.select(first);
        return true;
    }

    void convertToPolygons(Document& document)
    {
        const std::set<Id> curves = curvesOf(document);
        if (!curves.empty())
            change(document, "Convert to Polygon", [&](Model&) {
                for (const Id curve : curves)
                    document.mesh().curves[curve].kind = Curve::Kind::Polygon;
            });
    }

    Id groupFromSlice(Document& document, Id section)
    {
        const Model& model = document.model();
        const Plane plane = document.activeContent().sections[section].plane;
        Mesh lines;
        const auto visit = [&](const auto& self, const Definition& d, const Transform& at) -> void {
            const Plane cut = at.inverse().plane(plane);
            for (const Id f : d.mesh.faces.ids())
            {
                const Face& face = d.mesh.faces[f];
                const Vec3 along = normalized(cross(face.plane.normal, cut.normal));
                if (face.look.hidden || !model.isLayerVisible(face.look.layer) || along == Vec3{})
                    continue;
                // Where the line of both planes goes in and out of the face, one after the other.
                std::vector<Vec3> crossings;
                for (const Id e : d.mesh.faceEdges(f))
                {
                    const auto [a, b] = d.mesh.ends(e);
                    const double da = cut.distance(a), db = cut.distance(b);
                    if ((da < 0) != (db < 0))
                        crossings.push_back(lerp(a, b, da / (da - db)));
                }
                std::ranges::sort(crossings, {}, [&](Vec3 p) { return dot(p, along); });
                for (std::size_t i = 0; i + 1 < crossings.size(); i += 2)
                    if (const Vec3 a = at.point(crossings[i]), b = at.point(crossings[i + 1]); !same(a, b))
                    {
                        const Vec3 path[] = {plane.project(a), plane.project(b)};
                        (void)lines.addPath(path, false, {.viewDirection = {}, .makeFaces = false});
                    }
            }
            for (const Id i : d.instances.ids())
                if (const Instance& one = d.instances[i]; !one.hidden && model.isLayerVisible(one.layer))
                    self(self, model.definition(one.definition), at * one.at);
        };
        visit(visit, document.activeContent(), {});
        if (lines.edges.empty())
            return NONE;
        Id made = NONE;
        change(document, "Create Group from Slice", [&](Model& changed) {
            Definition content;
            content.kind = Definition::Kind::Group;
            content.name = "Group";
            Instance instance;
            instance.at = frameOn(plane.project(lines.bounds().center()), plane.normal);
            lines.transform(instance.at.inverse());
            content.mesh = std::move(lines);
            instance.definition = changed.definitions.add(std::make_shared<const Definition>(std::move(content)));
            made = document.active().instances.add(instance);
        });
        document.select({{Entity::Kind::Instance, made}});
        return made;
    }

    std::size_t markCenters(Document& document)
    {
        std::vector<Vec3> centers;
        for (const Id curve : curvesOf(document))
            if (const Curve& one = document.activeContent().mesh.curves[curve]; one.kind != Curve::Kind::Freehand)
                centers.push_back(one.center);
        if (centers.empty())
            return 0;
        change(document, "Point at Center", [&](Model&) {
            for (const Vec3 center : centers)
                document.active().guides.add({center, {}});
        });
        return centers.size();
    }
}
