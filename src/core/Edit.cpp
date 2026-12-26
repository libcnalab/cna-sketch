// SPDX-License-Identifier: MIT
#include "core/Edit.hpp"

#include "core/Import.hpp"
#include "core/Openings.hpp"

#include <algorithm>
#include <cmath>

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
                    box.add(inverse.point(d.guides[e.id].point));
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
                    box.add(inverse.point(d.sections[e.id].center));
                break;
            default: break;
            }
        return box;
    }

    void transformEntities(Document& document, const Selection& entities, const Transform& by)
    {
        Definition& d = document.active();
        Mesh& mesh = d.mesh;
        const std::set<Id> vertices = verticesOf(mesh, entities);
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
            if (by.isMirrored())
                for (const Id f : mesh.faces.ids())
                    if (Face& face = mesh.faces[f]; whole(face.outer))
                    {
                        // The front stays the front.
                        std::ranges::reverse(face.outer);
                        for (auto& hole : face.holes)
                            std::ranges::reverse(hole);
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
            mesh.moveVertices(to);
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

    Id pushPull(Document& document, Id face, double by, bool keepStart)
    {
        Definition& d = document.active();
        const Transform way = Transform::translation(d.mesh.faces[face].plane.normal * by);
        for (const Id i : stuckTo(document.model(), d, {face}))
            if (!d.instances[i].locked)
                d.instances[i].at = way * d.instances[i].at;
        return d.mesh.pushPull(face, by, keepStart);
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
        std::set<Id> along;
        for (const auto& [a, b] : lines)
        {
            const Vec3 ends[]{a, b};
            for (const Id e : mesh.addPath(ends, false, drawing).edges)
                along.insert(e);
        }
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
