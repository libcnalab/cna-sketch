// SPDX-License-Identifier: MIT
#include "core/Openings.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace sketch
{
    namespace
    {
        constexpr double LEVEL = 1e-4; ///< how far from horizontal or vertical still is

        using Segments = std::vector<std::pair<Vec3, Vec3>>;

        /// The edges of a definition that lie in the plane z = 0 of the outermost one.
        void collect(const Model& model, Id definition, const Transform& at, bool own, bool nested, int deep, Segments& into)
        {
            const Definition& d = model.definition(definition);
            if (own)
                for (const Id e : d.mesh.edges.ids())
                {
                    const auto [a, b] = d.mesh.ends(e);
                    const Vec3 p = at.point(a), q = at.point(b);
                    if (std::abs(p.z) <= TOLERANCE && std::abs(q.z) <= TOLERANCE)
                        into.emplace_back(Vec3{p.x, p.y, 0}, Vec3{q.x, q.y, 0});
                }
            if (nested && deep < 12)
                for (const Id i : d.instances.ids())
                    collect(model, d.instances[i].definition, at * d.instances[i].at, true, true, deep + 1, into);
        }

        /// The outer borders of everything that these lines enclose.
        std::vector<std::vector<Vec3>> bordersOf(const Segments& lines)
        {
            Mesh mesh;
            Mesh::Drawing quiet;
            quiet.makeFaces = false;
            for (const auto& [a, b] : lines)
            {
                const Vec3 ends[]{a, b};
                mesh.addPath(ends, false, quiet);
            }
            mesh.findFaces(mesh.edges.ids().list(), {});
            // Every piece that is enclosed has a face now, so that only the border has an edge with a single one.
            std::map<Id, std::vector<Id>> next;
            std::set<Id> open;
            for (const Id e : mesh.edges.ids())
                if (mesh.edges[e].faces.size() == 1)
                {
                    open.insert(e);
                    next[mesh.edges[e].a].push_back(e);
                    next[mesh.edges[e].b].push_back(e);
                }
            std::vector<std::vector<Vec3>> loops;
            while (!open.empty())
            {
                Loop way{mesh.edges[*open.begin()].a};
                for (;;)
                {
                    const auto& around = next[way.back()];
                    const auto e = std::ranges::find_if(around, [&](Id one) { return open.contains(one); });
                    if (e == around.end())
                        break;
                    open.erase(*e);
                    const Id to = mesh.edges[*e].other(way.back());
                    // Where two pieces touch at a corner, each gets a loop of its own.
                    if (const auto before = std::ranges::find(way, to); before != way.end())
                    {
                        const Loop loop(before, way.end());
                        if (loop.size() > 2)
                            loops.push_back(mesh.points(loop));
                        way.erase(before + 1, way.end());
                    }
                    else
                        way.push_back(to);
                }
            }
            return loops;
        }

        std::uint64_t mixed(std::uint64_t hash, std::uint64_t value) { return (hash ^ (value + 0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U))) * 1099511628211ULL; }

        std::uint64_t deepStamp(const Model& model, Id definition, int deep = 0)
        {
            const Definition& d = model.definition(definition);
            std::uint64_t hash = d.stamp;
            if (deep < 12)
                for (const Id i : d.instances.ids())
                    hash = mixed(hash, deepStamp(model, d.instances[i].definition, deep + 1));
            return hash;
        }

        bool cuts(const Model& model, const Instance& instance)
        {
            const Definition& d = model.definition(instance.definition);
            return instance.glued && d.cutsOpening && d.glue != Definition::Glue::None;
        }

        std::vector<Vec2> flat(const PlaneFrame& frame, const std::vector<Vec3>& points)
        {
            std::vector<Vec2> all;
            for (const Vec3 p : points)
                all.push_back(frame.to2D(p));
            return all;
        }

        std::vector<Piece> cutOut(const Mesh& mesh, Id face, const std::vector<std::vector<Vec3>>& openings)
        {
            const Face& f = mesh.faces[face];
            const PlaneFrame frame(f.plane);
            const std::vector<Vec2> outer = flat(frame, mesh.points(f.outer));
            std::vector<std::vector<Vec2>> holes, outlines;
            for (const Loop& hole : f.holes)
                holes.push_back(flat(frame, mesh.points(hole)));
            for (const auto& opening : openings)
                outlines.push_back(flat(frame, opening));

            // Everything is drawn into one plane; what the lines make of it is sorted afterwards.
            Mesh plane;
            Mesh::Drawing quiet;
            quiet.makeFaces = false;
            const auto draw = [&](const std::vector<Vec2>& loop) {
                std::vector<Vec3> points;
                for (const Vec2 p : loop)
                    points.push_back({p.x, p.y, 0});
                plane.addPath(points, true, quiet);
            };
            draw(outer);
            std::ranges::for_each(holes, draw);
            std::ranges::for_each(outlines, draw);
            plane.findFaces(plane.edges.ids().list(), {});

            std::vector<Piece> pieces;
            const auto contains = [](Vec2 p) { return [p](const std::vector<Vec2>& loop) { return isInside(loop, p); }; };
            for (const Id g : plane.faces.ids())
            {
                const Face& cell = plane.faces[g];
                const auto to2D = [&](const Loop& loop) {
                    std::vector<Vec2> all;
                    for (const Vec3 p : plane.points(loop))
                        all.push_back({p.x, p.y});
                    if (cell.plane.normal.z < 0)
                        std::ranges::reverse(all);
                    return all;
                };
                const std::vector<Vec2> border = to2D(cell.outer);
                std::vector<std::vector<Vec2>> inner;
                for (const Loop& hole : cell.holes)
                    inner.push_back(to2D(hole));
                const auto p = pointInside(border, inner);
                if (!p || !isInside(outer, *p) || std::ranges::any_of(holes, contains(*p)) || std::ranges::any_of(outlines, contains(*p)))
                    continue;
                Piece& piece = pieces.emplace_back();
                const auto to3D = [&](const std::vector<Vec2>& loop) {
                    std::vector<Vec3> all;
                    for (const Vec2 q : loop)
                        all.push_back(frame.to3D(q));
                    return all;
                };
                piece.outer = to3D(border);
                for (const auto& hole : inner)
                    piece.holes.push_back(to3D(hole));
            }
            return pieces;
        }
    }

    bool sticksTo(Definition::Glue glue, Vec3 normal)
    {
        const double up = std::abs(normalized(normal).z);
        switch (glue)
        {
        case Definition::Glue::None: return false;
        case Definition::Glue::Any: return true;
        case Definition::Glue::Horizontal: return up > 1 - LEVEL;
        case Definition::Glue::Vertical: return up < LEVEL;
        case Definition::Glue::Sloped: return up >= LEVEL && up <= 1 - LEVEL;
        }
        return false;
    }

    Transform frameOn(Vec3 point, Vec3 normal)
    {
        const Vec3 z = normalized(normal), x = anyPerpendicular(z);
        return {x, cross(z, x), z, point};
    }

    Transform standing(Definition::Glue glue) { return glue == Definition::Glue::Vertical ? Transform{X_AXIS, Z_AXIS, -Y_AXIS, {}} : Transform{}; }

    Id faceUnder(const Model& model, const Definition& around, const Instance& instance)
    {
        const Plane plane = Plane::through(instance.at.t, instance.at.normal(Z_AXIS));
        std::vector<Id> level;
        for (const Id f : around.mesh.faces.ids())
            if (around.mesh.faces[f].plane.coincides(plane, instance.at.t))
                level.push_back(f);
        if (level.empty())
            return NONE;
        // The middle says more than the origin, which may be on the border between two faces.
        std::vector<Vec3> places;
        if (const Box box = model.bounds(instance.definition); !box.isEmpty())
            places.push_back(instance.at.point({box.center().x, box.center().y, 0}));
        places.push_back(instance.at.t);
        for (const auto& loop : outlineOf(model, instance.definition))
            for (const Vec3 p : loop)
                places.push_back(instance.at.point(p));
        for (const Vec3 p : places)
            for (const Id f : level)
                if (around.mesh.faceContains(f, p))
                    return f;
        return NONE;
    }

    Id hostOf(const Model& model, const Definition& around, const Instance& instance)
    {
        return instance.glued && model.definition(instance.definition).glue != Definition::Glue::None ? faceUnder(model, around, instance) : NONE;
    }

    std::vector<Id> stuckTo(const Model& model, const Definition& around, const std::set<Id>& faces)
    {
        std::vector<Id> all;
        if (!faces.empty())
            for (const Id i : around.instances.ids())
                if (const Id host = hostOf(model, around, around.instances[i]); host != NONE && faces.contains(host))
                    all.push_back(i);
        return all;
    }

    std::vector<std::vector<Vec3>> outlineOf(const Model& model, Id definition)
    {
        // While a window is moved, the same is asked for every picture.
        thread_local std::unordered_map<std::uint64_t, std::vector<std::vector<Vec3>>> known;
        const std::uint64_t stamp = deepStamp(model, definition);
        if (const auto at = known.find(stamp); at != known.end())
            return at->second;
        if (known.size() > 200)
            known.clear();
        Segments lines;
        collect(model, definition, {}, true, false, 0, lines);
        auto loops = bordersOf(lines);
        if (loops.empty())
        {
            lines.clear();
            collect(model, definition, {}, false, true, 0, lines);
            loops = bordersOf(lines);
        }
        return known[stamp] = loops;
    }

    std::map<Id, std::vector<Piece>> cutFaces(const Model& model, const Definition& definition)
    {
        std::map<Id, std::vector<std::vector<Vec3>>> openings;
        const Mesh& mesh = definition.mesh;
        for (const Id i : definition.instances.ids())
        {
            const Instance& instance = definition.instances[i];
            if (!cuts(model, instance) || hostOf(model, definition, instance) == NONE)
                continue;
            std::vector<std::vector<Vec3>> loops = outlineOf(model, instance.definition);
            if (loops.empty())
                continue;
            Box around;
            for (auto& loop : loops)
                for (Vec3& p : loop)
                {
                    p = instance.at.point(p);
                    around.add(p);
                }
            const Vec3 normal = instance.at.normal(Z_AXIS), away = dot(normal, instance.at.z) < 0 ? -normal : normal;
            const Plane plane = Plane::through(instance.at.t, away);
            // The far side of a wall that is no thicker than what is put into it is opened, too.
            const double deep = std::max(0.0, -model.bounds(instance.definition).low.z) * std::abs(dot(instance.at.z, away));
            for (const Id f : mesh.faces.ids())
            {
                const Face& face = mesh.faces[f];
                const Vec3 corner = mesh.position(face.outer.front());
                const double behind = -plane.distance(corner);
                const bool here = face.plane.coincides(plane, corner);
                if (!here && (dot(face.plane.normal, away) > -1 + 1e-9 || behind <= TOLERANCE || behind > deep + TOLERANCE))
                    continue;
                const Vec3 shift = here ? Vec3{} : away * -behind;
                Box moved = around;
                moved.low += shift;
                moved.high += shift;
                if (!mesh.faceBounds(f).overlaps(moved))
                    continue;
                for (auto loop : loops)
                {
                    for (Vec3& p : loop)
                        p = face.plane.project(p + shift);
                    openings[f].push_back(std::move(loop));
                }
            }
        }
        std::map<Id, std::vector<Piece>> result;
        for (const auto& [face, loops] : openings)
            result.emplace(face, cutOut(mesh, face, loops));
        return result;
    }

    std::vector<Vec3> trianglesOf(const std::vector<Piece>& pieces, const Plane& plane)
    {
        const PlaneFrame frame(plane);
        std::vector<Vec3> all;
        for (const Piece& piece : pieces)
        {
            std::vector<Vec3> corners = piece.outer;
            std::vector<std::vector<Vec2>> holes;
            for (const auto& hole : piece.holes)
            {
                corners.insert(corners.end(), hole.begin(), hole.end());
                holes.push_back(flat(frame, hole));
            }
            for (const int i : triangulate(flat(frame, piece.outer), holes))
                all.push_back(corners[static_cast<std::size_t>(i)]);
        }
        return all;
    }

    double areaOf(const Model& model, const Definition& definition, Id face)
    {
        const auto cut = cutFaces(model, definition);
        const auto at = cut.find(face);
        if (at == cut.end())
            return definition.mesh.area(face);
        const auto corners = trianglesOf(at->second, definition.mesh.faces[face].plane);
        double sum = 0;
        for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
            sum += length(cross(corners[i + 1] - corners[i], corners[i + 2] - corners[i])) / 2;
        return sum;
    }

    std::uint64_t stampWithOpenings(const Model& model, const Definition& definition)
    {
        std::uint64_t hash = definition.stamp;
        for (const Id i : definition.instances.ids())
            if (cuts(model, definition.instances[i]))
                hash = mixed(hash, deepStamp(model, definition.instances[i].definition));
        return hash;
    }
}
