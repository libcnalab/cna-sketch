// SPDX-License-Identifier: MIT
#include "core/Solids.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>

#include "core/Commands.hpp"

namespace sketch::solids
{
    namespace
    {
        constexpr double STEP = 5 * TOLERANCE; ///< from a face to one of its sides

        /// The places on a line where it meets the border of a face: crossings and corners. The line lies in the plane.
        void stopsOf(const Flat& flat, Vec3 origin, Vec3 direction, std::vector<double>& stops)
        {
            const Vec3 side = normalized(cross(flat.plane.normal, direction));
            for (const auto& [p, q] : flat.border)
            {
                const double a = dot(p - origin, side), b = dot(q - origin, side);
                if (std::abs(a) <= TOLERANCE)
                    stops.push_back(dot(p - origin, direction));
                if (std::abs(b) <= TOLERANCE)
                    stops.push_back(dot(q - origin, direction));
                if (std::abs(a) > TOLERANCE && std::abs(b) > TOLERANCE && (a < 0) != (b < 0))
                    stops.push_back(dot(lerp(p, q, a / (a - b)) - origin, direction));
            }
        }
        template <typename Inside>
        void pieces(std::vector<double>& stops, Vec3 origin, Vec3 direction, const Inside& inside, Segments& into)
        {
            std::ranges::sort(stops);
            double from = 0;
            for (std::size_t i = 0; i < stops.size(); ++i)
            {
                if (i > 0 && stops[i] - from > TOLERANCE)
                {
                    if (inside(origin + direction * ((from + stops[i]) / 2)))
                        into.emplace_back(origin + direction * from, origin + direction * stops[i]);
                }
                else if (i > 0)
                    continue;
                from = stops[i];
            }
        }

        /// A body for asking what is inside.
        class Body
        {
        public:
            explicit Body(const Mesh& mesh) : box_(mesh.bounds())
            {
                for (const Id f : mesh.faces.ids())
                {
                    const auto corners = mesh.triangles(f);
                    for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                        triangles_.push_back({corners[i], corners[i + 1], corners[i + 2]});
                }
            }
            [[nodiscard]] bool contains(Vec3 p) const
            {
                Box here;
                here.add(p);
                if (triangles_.empty() || !box_.overlaps(here))
                    return false;
                // A ray that passes an edge says nothing for sure; then another one is asked.
                bool answer = false;
                for (int attempt = 0; attempt < 12; ++attempt)
                {
                    const double turn = 0.7548776662 * (attempt + 1), rise = 0.5698402910 * (attempt + 1);
                    const Vec3 direction = normalized({std::cos(turn * 6.283185), std::sin(turn * 6.283185), 2 * (rise - std::floor(rise)) - 1.03});
                    bool sure = true;
                    answer = false;
                    for (const auto& [a, b, c] : triangles_)
                    {
                        const Vec3 u = b - a, v = c - a, q = cross(direction, v);
                        const double det = dot(u, q), size = length(u) * length(v);
                        if (std::abs(det) < 1e-9 * size)
                        {
                            const Vec3 n = cross(u, v);
                            sure = sure && std::abs(dot(p - a, n)) > TOLERANCE * length(n);
                            continue;
                        }
                        const Vec3 s = p - a, r = cross(s, u);
                        const double x = dot(s, q) / det, y = dot(direction, r) / det, t = dot(v, r) / det;
                        constexpr double close = 1e-7;
                        if (t < 0 || x < -close || y < -close || x + y > 1 + close)
                            continue;
                        if (x < close || y < close || x + y > 1 - close)
                            sure = false;
                        answer = !answer;
                    }
                    if (sure)
                        break;
                }
                return answer;
            }

        private:
            std::vector<std::array<Vec3, 3>> triangles_;
            Box box_;
        };

        std::optional<Vec3> middleOf(const Mesh& mesh, Id face)
        {
            const Face& f = mesh.faces[face];
            const PlaneFrame frame(f.plane);
            const auto flat = [&](const Loop& loop) {
                std::vector<Vec2> all;
                for (const Vec3 p : mesh.points(loop))
                    all.push_back(frame.to2D(p));
                return all;
            };
            std::vector<std::vector<Vec2>> holes;
            for (const Loop& hole : f.holes)
                holes.push_back(flat(hole));
            const auto p = pointInside(flat(f.outer), holes);
            return p ? std::optional(frame.to3D(*p)) : std::nullopt;
        }

        void turnOutwards(Mesh& mesh, const Body& body)
        {
            for (const Id f : mesh.faces.ids().list())
                if (const auto p = middleOf(mesh, f); p && body.contains(*p + mesh.faces[f].plane.normal * STEP))
                    mesh.reverse(f);
        }

        std::vector<Flat> flatsOf(const Mesh& mesh)
        {
            std::vector<Flat> all;
            for (const Id f : mesh.faces.ids())
                all.push_back(flatOf(mesh, f));
            return all;
        }

        void draw(Mesh& mesh, const Segments& lines)
        {
            Mesh::Drawing drawing;
            drawing.makeFaces = false;
            for (const auto& [a, b] : lines)
            {
                const Vec3 ends[]{a, b};
                mesh.addPath(ends, false, drawing);
            }
        }

        enum class Where : std::uint8_t { Outside, Inside, Alike, Against }; ///< the last two: on a face of the other that looks the same way or the other way

        std::map<Id, Where> sorted(const Mesh& mesh, const std::vector<Flat>& others, const Body& other)
        {
            std::map<Id, Where> result;
            for (const Id f : mesh.faces.ids())
            {
                const auto p = middleOf(mesh, f);
                if (!p)
                    continue;
                const Vec3 normal = mesh.faces[f].plane.normal;
                const auto on = std::ranges::find_if(others, [&](const Flat& one) { return parallel(one.plane.normal, normal, 1e-5) && one.plane.contains(*p) && one.contains(*p); });
                result[f] = on != others.end() ? (dot(on->plane.normal, normal) > 0 ? Where::Alike : Where::Against) : other.contains(*p) ? Where::Inside : Where::Outside;
            }
            return result;
        }

        /// Whether both sides of an edge are one face to the eye.
        bool divides(const Mesh& mesh, const Edge& edge)
        {
            if (edge.faces.size() != 2)
                return false;
            const Face &a = mesh.faces[edge.faces[0]], &b = mesh.faces[edge.faces[1]];
            return a.plane.coincides(b.plane, mesh.position(edge.a)) && a.plane.contains(mesh.position(edge.b)) && b.plane.contains(mesh.position(edge.b));
        }
    }

    const char* nameOf(Operation operation)
    {
        static constexpr const char* names[] = {"Outer Shell", "Union", "Intersect", "Subtract", "Trim", "Split"};
        return names[static_cast<std::size_t>(operation)];
    }

    bool Flat::contains(Vec3 p) const
    {
        const PlaneFrame frame(plane);
        const Vec2 at = frame.to2D(p);
        bool inside = false;
        for (const auto& [a, b] : border)
        {
            const Vec2 u = frame.to2D(a), v = frame.to2D(b);
            if (length(u + (v - u) * nearestOnSegment(u, v, at) - at) <= TOLERANCE)
                return true;
            if ((u.y > at.y) != (v.y > at.y) && at.x < u.x + (at.y - u.y) / (v.y - u.y) * (v.x - u.x))
                inside = !inside;
        }
        return inside;
    }

    Flat flatOf(const Mesh& mesh, Id face, const Transform& at)
    {
        const Face& f = mesh.faces[face];
        Flat flat;
        const auto add = [&](const Loop& loop) {
            for (std::size_t i = 0; i < loop.size(); ++i)
            {
                flat.border.emplace_back(at.point(mesh.position(loop[i])), at.point(mesh.position(loop[(i + 1) % loop.size()])));
                flat.box.add(flat.border.back().first);
            }
        };
        add(f.outer);
        std::ranges::for_each(f.holes, add);
        flat.plane = at.isIdentity() ? f.plane : Plane::through(flat.border.front().first, at.normal(f.plane.normal));
        return flat;
    }

    void meet(const Flat& a, const Flat& b, Segments& into)
    {
        if (!a.box.overlaps(b.box))
            return;
        std::vector<double> stops;
        const Vec3 along = cross(a.plane.normal, b.plane.normal);
        const double square = dot(along, along);
        if (square < 1e-12)
        {
            if (std::abs(a.plane.distance(b.border.front().first)) > TOLERANCE)
                return;
            for (const auto& [p, q] : b.border)
            {
                const double size = distance(p, q);
                if (size <= TOLERANCE)
                    continue;
                const Vec3 direction = (q - p) / size;
                stops = {0, size};
                stopsOf(a, p, direction, stops);
                std::erase_if(stops, [&](double t) { return t < 0 || t > size; });
                pieces(stops, p, direction, [&](Vec3 at) { return a.contains(at); }, into);
            }
            return;
        }
        const Vec3 origin = (cross(b.plane.normal, along) * a.plane.offset + cross(along, a.plane.normal) * b.plane.offset) / square, direction = along / std::sqrt(square);
        std::vector<double> first, second;
        stopsOf(a, origin, direction, first);
        stopsOf(b, origin, direction, second);
        if (first.empty() || second.empty())
            return;
        stops = first;
        stops.insert(stops.end(), second.begin(), second.end());
        pieces(stops, origin, direction, [&](Vec3 at) { return a.contains(at) && b.contains(at); }, into);
    }

    std::optional<Mesh> join(const Mesh& a, const Mesh& b, Join how)
    {
        const Body bodyA(a), bodyB(b);
        Mesh first = a, second = b;
        turnOutwards(first, bodyA);
        turnOutwards(second, bodyB);
        const auto flatsA = flatsOf(first), flatsB = flatsOf(second);

        // Both get edges where they meet, so that every face is wholly inside the other body or wholly outside.
        Segments forA, forB, dividers;
        for (const Mesh* one : {&first, &second})
            for (const Id e : one->edges.ids())
                if (divides(*one, one->edges[e]))
                    dividers.push_back(one->ends(e));
        for (const Flat& p : flatsA)
            for (const Flat& q : flatsB)
            {
                if (!p.box.overlaps(q.box))
                    continue;
                if (parallel(p.plane.normal, q.plane.normal, 1e-6))
                {
                    meet(p, q, forA);
                    meet(q, p, forB);
                }
                else
                {
                    Segments lines;
                    meet(p, q, lines);
                    forA.insert(forA.end(), lines.begin(), lines.end());
                    forB.insert(forB.end(), lines.begin(), lines.end());
                }
            }
        draw(first, forA);
        draw(second, forB);

        std::set<Id> keepA, keepB;
        for (const auto& [f, where] : sorted(first, flatsB, bodyB))
            if (how == Join::Union ? where == Where::Outside || where == Where::Alike : how == Join::Intersect ? where == Where::Inside || where == Where::Alike : where == Where::Outside || where == Where::Against)
                keepA.insert(f);
        for (const auto& [f, where] : sorted(second, flatsA, bodyA))
            if (where == (how == Join::Union ? Where::Outside : Where::Inside))
                keepB.insert(f);
        Mesh result = first.extract({}, keepA), rest = second.extract({}, keepB);
        if (how == Join::Subtract)
            for (const Id f : rest.faces.ids().list())
                rest.reverse(f);
        if (!rest.empty())
            result.insert(rest, {});
        if (result.empty())
            return result;

        // What only the cutting has divided is one again.
        std::vector<Id> gone;
        for (const Id e : result.edges.ids())
            if (divides(result, result.edges[e]) && result.faces[result.edges[e].faces[0]].look == result.faces[result.edges[e].faces[1]].look)
            {
                const auto [p, q] = result.ends(e);
                const Vec3 middle = lerp(p, q, 0.5);
                if (std::ranges::none_of(dividers, [&](const auto& line) { return same(lerp(line.first, line.second, nearestOnSegment(line.first, line.second, middle)), middle); }))
                    gone.push_back(e);
            }
        result.erase(gone, {});
        for (const Id v : result.vertices.ids().list())
            if (result.vertices.has(v))
                (void)result.heal(v);
        turnOutwards(result, Body(result));
        return result.isSolid() ? std::optional(std::move(result)) : std::nullopt;
    }

    void fillHollows(Mesh& mesh)
    {
        std::set<Id> hollow;
        for (const Mesh::Part& part : mesh.parts())
            if (part.depth > 0)
                hollow.insert(part.faces.begin(), part.faces.end());
        std::set<Id> edges;
        for (const Id f : hollow)
            for (const Id e : mesh.faceEdges(f))
                edges.insert(e);
        for (const Id f : hollow)
            mesh.removeFace(f);
        for (const Id e : edges)
            if (mesh.edges.has(e))
                mesh.removeEdge(e);
    }
}

namespace sketch::commands
{
    namespace
    {
        void run(Document& document, const std::string& name, const std::function<void()>& what)
        {
            change(document, name, [&](Model&) { what(); });
        }

        struct Source
        {
            solids::Flat flat;
            int owner; ///< the same for faces of one group; -1 for those of the open one
        };
        void collect(const Model& model, const Mesh& mesh, const Transform& at, int owner, std::vector<Source>& into)
        {
            for (const Id f : mesh.faces.ids())
                if (const FaceLook& look = mesh.faces[f].look; !look.hidden && model.isLayerVisible(look.layer))
                    into.push_back({solids::flatOf(mesh, f, at), owner});
        }
        /// Everything that is visible in a definition.
        void collect(const Model& model, Id definition, const Transform& at, int& owners, std::vector<Source>& into, int deep = 0)
        {
            const Definition& d = model.definition(definition);
            collect(model, d.mesh, at, owners++, into);
            if (deep < 40)
                for (const Id i : d.instances.ids())
                    if (const Instance& one = d.instances[i]; !one.hidden && model.isLayerVisible(one.layer))
                        collect(model, one.definition, at * one.at, owners, into, deep + 1);
        }
    }

    std::size_t intersectFaces(Document& document, With with)
    {
        const Model& model = document.model();
        const Definition& active = document.activeContent();
        std::vector<Source> chosen, others;
        int owners = 0;
        for (const Id f : document.selected(Entity::Kind::Face))
            chosen.push_back({solids::flatOf(active.mesh, f), -1});
        for (const Id i : document.selected(Entity::Kind::Instance))
            collect(model, active.instances[i].definition, active.instances[i].at, owners, chosen);
        if (with != With::Selection)
        {
            collect(model, active.mesh, {}, -1, others);
            // Counted as before, so that a selected group is known again and does not meet itself.
            int again = 0;
            std::set<Id> done;
            for (const Id i : document.selected(Entity::Kind::Instance))
            {
                collect(model, active.instances[i].definition, active.instances[i].at, again, others);
                done.insert(i);
            }
            for (const Id i : active.instances.ids())
                if (const Instance& one = active.instances[i]; !done.contains(i) && !one.hidden && model.isLayerVisible(one.layer))
                    collect(model, one.definition, one.at, again, others);
            if (with == With::Model && !document.path().empty())
            {
                // The rest of the model, without the open group and what is in it.
                Transform at = document.activeTransform().inverse();
                const Definition* here = &model.root();
                for (const Id step : document.path())
                {
                    collect(model, here->mesh, at, again++, others);
                    for (const Id i : here->instances.ids())
                        if (const Instance& one = here->instances[i]; i != step && !one.hidden && model.isLayerVisible(one.layer))
                            collect(model, one.definition, at * one.at, again, others);
                    at = at * here->instances[step].at;
                    here = &model.definition(here->instances[step].definition);
                }
            }
        }
        solids::Segments lines;
        for (const Source& a : chosen)
            for (const Source& b : with == With::Selection ? chosen : others)
                if (&a != &b && (a.owner != b.owner || a.owner == -1))
                    meet(a.flat, b.flat, lines);
        // Where faces of the open group meet at their own edges, there is nothing to draw.
        std::erase_if(lines, [&](const auto& line) {
            return std::ranges::any_of(active.mesh.edges.ids().list(), [&](Id e) {
                const auto [p, q] = active.mesh.ends(e);
                const auto on = [&](Vec3 v) { return same(lerp(p, q, nearestOnSegment(p, q, v)), v); };
                return on(line.first) && on(line.second);
            });
        });
        const auto before = [](Vec3 a, Vec3 b) { return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z); };
        solids::Segments drawn;
        for (auto [a, b] : lines)
        {
            if (before(b, a))
                std::swap(a, b);
            if (std::ranges::none_of(drawn, [&](const auto& one) { return same(one.first, a) && same(one.second, b); }))
                drawn.emplace_back(a, b);
        }
        if (drawn.empty())
            return 0;
        run(document, "Intersect Faces", [&] {
            Mesh::Drawing drawing;
            drawing.makeFaces = false;
            drawing.layer = document.model().activeLayer;
            for (const auto& [a, b] : drawn)
            {
                const Vec3 ends[]{a, b};
                document.mesh().addPath(ends, false, drawing);
            }
            Selection rest = document.selection();
            std::erase_if(rest, [&](const Entity& e) { return !document.exists(e); });
            document.select(std::move(rest));
        });
        return drawn.size();
    }

    bool isSolid(const Document& document, Id instance)
    {
        const Definition& d = document.activeContent();
        if (!d.instances.has(instance))
            return false;
        const Definition& content = document.model().definition(d.instances[instance].definition);
        return content.instances.empty() && content.guides.empty() && content.notes.empty() && content.dimensions.empty() && content.sections.empty() && content.mesh.isSolid();
    }

    std::string combine(Document& document, solids::Operation operation, const std::vector<Id>& bodies)
    {
        using solids::Join;
        using solids::Operation;
        const Definition& active = document.activeContent();
        if (bodies.size() < (operation == Operation::OuterShell ? 1U : 2U))
            return "Two solid groups are needed.";
        std::vector<Mesh> meshes;
        for (const Id i : bodies)
        {
            if (!isSolid(document, i))
                return "Only solid groups can be used: every edge has two faces, and nothing else is in them.";
            if (active.instances[i].locked)
                return "What is locked stays as it is.";
            const Instance& one = active.instances[i];
            Mesh mesh;
            mesh.insert(document.model().definition(one.definition).mesh, one.at);
            // What had the colour of its group keeps it.
            if (one.material != NONE)
                for (const Id f : mesh.faces.ids())
                    for (Id* const m : {&mesh.faces[f].look.front, &mesh.faces[f].look.back})
                        *m = *m == NONE ? one.material : *m;
            meshes.push_back(std::move(mesh));
        }
        std::vector<std::pair<std::string, Mesh>> made;
        std::vector<Id> stay;
        static constexpr const char* FAILED = "What would come out is no solid body, as they touch along an edge or in a point.";
        const auto add = [&](const char* name, const Mesh& a, const Mesh& b, Join how) {
            auto result = join(a, b, how);
            if (result && !result->empty())
                made.emplace_back(name, std::move(*result));
            return result.has_value();
        };
        if (!solids::isOrdered(operation))
        {
            Mesh all = std::move(meshes.front());
            for (std::size_t i = 1; i < meshes.size(); ++i)
            {
                auto next = join(all, meshes[i], operation == Operation::Intersect ? Join::Intersect : Join::Union);
                if (!next)
                    return FAILED;
                all = std::move(*next);
            }
            if (operation == Operation::OuterShell)
            {
                if (meshes.size() == 1)
                    all = join(all, Mesh{}, Join::Union).value_or(all); // turns the fronts outside
                solids::fillHollows(all);
            }
            if (all.empty())
                return "They have nothing in common.";
            made.emplace_back(nameOf(operation), std::move(all));
        }
        else
        {
            const Mesh &cutter = meshes[0], &body = meshes[1];
            const auto common = join(body, cutter, Join::Intersect);
            if (!common)
                return FAILED;
            if (common->empty())
                return "They have nothing in common.";
            if (!add("Difference", body, cutter, Join::Subtract))
                return FAILED;
            if (operation == Operation::Split)
            {
                if (!add("Difference", cutter, body, Join::Subtract))
                    return FAILED;
                made.emplace_back("Intersection", *common);
            }
            if (operation == Operation::Trim)
                stay.push_back(bodies[0]);
            if (made.empty())
                return "Nothing would be left.";
        }
        run(document, nameOf(operation), [&] {
            Definition& d = document.active();
            const Id layer = d.instances[bodies.back()].layer;
            for (const Id i : bodies)
                if (std::ranges::find(stay, i) == stay.end())
                    d.instances.remove(i);
            Selection all;
            for (auto& [name, mesh] : made)
            {
                Definition content;
                content.kind = Definition::Kind::Group;
                content.name = name;
                const Vec3 origin = mesh.bounds().low;
                mesh.transform(Transform::translation(-origin));
                content.mesh = std::move(mesh);
                Instance instance;
                instance.definition = document.change().definitions.add(std::make_shared<const Definition>(std::move(content)));
                instance.at = Transform::translation(origin);
                instance.layer = layer;
                all.insert({Entity::Kind::Instance, document.active().instances.add(std::move(instance))});
            }
            document.select(std::move(all));
        });
        return {};
    }
}
