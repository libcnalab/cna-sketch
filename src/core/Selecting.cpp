// SPDX-License-Identifier: MIT
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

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

    namespace
    {
        /// The vertices of a curve in their order, and whether it is closed; empty when it is not in one piece.
        std::pair<std::vector<Id>, bool> pointsOf(const Mesh& mesh, Id curve)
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
    }

    bool canReshape(const Document& document, Id curve)
    {
        const Mesh& mesh = document.activeContent().mesh;
        if (!mesh.curves.has(curve) || mesh.curves[curve].kind == Curve::Kind::Freehand || !(mesh.curves[curve].radius > 0))
            return false;
        const auto [points, closed] = pointsOf(mesh, curve);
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
        const auto [order, closed] = pointsOf(before, curve);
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
        if (closed)
            shape.radius = radius;
        shape.segments = segments;
        const double whole = closed ? 2 * std::numbers::pi : step * static_cast<double>(order.size() - 1);
        std::vector<Vec3> points;
        for (int i = 0; i < segments + (closed ? 0 : 1); ++i)
            points.push_back(shape.center + Transform::rotation({}, axis, whole * i / segments).vector(u) * (shape.radius / length(u)));
        if (!closed)
            points.back() = place(order.back());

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
        change(document, "Change Curve", [&](Model&) {
            Mesh& mesh = document.mesh();
            mesh.erase(old, {});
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
        });
        document.select(made);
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
