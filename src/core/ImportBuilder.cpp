// SPDX-License-Identifier: MIT
#include "core/ImportBuilder.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "core/Image.hpp"

namespace sketch::imports
{
    void Builder::place(Vec3 p)
    {
        if (std::max({std::abs(p.x), std::abs(p.y), std::abs(p.z)}) > FARTHEST)
            throw std::runtime_error("The model would be larger than 1000 km. Is the unit right?");
        places_.push_back(p);
    }

    /// The vertex of the present part at one of the file's places; places that are the same for the model are one.
    Id Builder::vertex(int place)
    {
        if (place < 0)
            return NONE;
        Part& part = parts_.back();
        const auto [at, fresh] = part.vertexOf.try_emplace(place, NONE);
        if (!fresh)
            return at->second;
        const Vec3 p = places_[static_cast<std::size_t>(place)];
        const auto cell = [](double v) { return static_cast<long long>(std::floor(v / (4 * TOLERANCE))); };
        const long long x = cell(p.x), y = cell(p.y), z = cell(p.z);
        for (long long i = x - 1; i <= x + 1; ++i)
            for (long long j = y - 1; j <= y + 1; ++j)
                for (long long k = z - 1; k <= z + 1; ++k)
                    if (const auto some = part.near.find({i, j, k}); some != part.near.end())
                        for (const Id v : some->second)
                            if (same(part.mesh.position(v), p))
                                return at->second = v;
        const Id v = part.mesh.addVertex(p);
        part.near[{x, y, z}].push_back(v);
        return at->second = v;
    }

    void Builder::addPolygon(const std::vector<Corner>& given)
    {
        Part& part = parts_.back();
        std::vector<Corner> corners;
        std::vector<Id> loop;
        for (std::size_t i = 0; i < given.size(); ++i)
        {
            const Id v = vertex(given[i].place);
            if (v == NONE)
                throw std::runtime_error("The file is damaged: a face has a corner that is nowhere.");
            if (!loop.empty() && (loop.back() == v || (loop.front() == v && i + 1 == given.size())))
                continue;
            corners.push_back(given[i]);
            loop.push_back(v);
        }
        if (loop.size() < 3)
        {
            ++result_.skipped;
            return;
        }
        std::vector<Vec3> points = part.mesh.points(loop);
        Vec3 normal;
        for (std::size_t i = 0; i < points.size(); ++i)
            normal += cross(points[i] - points[0], points[(i + 1) % points.size()] - points[0]);
        if (length(normal) <= TOLERANCE * TOLERANCE)
        {
            ++result_.skipped;
            return;
        }
        std::vector<Id> sortedLoop = loop;
        std::ranges::sort(sortedLoop);
        const bool simple = std::ranges::adjacent_find(sortedLoop) == sortedLoop.end();
        Vec3 middle;
        for (const Vec3 p : points)
            middle += p / static_cast<double>(points.size());
        const Plane plane = Plane::through(middle, normal);
        if (loop.size() == 3 || (simple && std::ranges::all_of(points, [&](Vec3 p) { return std::abs(plane.distance(p)) <= TOLERANCE / 2; })))
        {
            add(corners, loop);
            return;
        }
        // Not flat, or with a hole to which a cut leads: in triangles, which may become one again.
        const PlaneFrame frame(plane);
        std::vector<Vec2> flat;
        for (const Vec3 p : points)
            flat.push_back(frame.to2D(p));
        const auto pieces = triangulate(flat, {});
        for (std::size_t i = 0; i + 2 < pieces.size(); i += 3)
        {
            std::vector<Corner> some;
            std::vector<Id> three;
            for (std::size_t k = 0; k < 3; ++k)
            {
                some.push_back(corners[static_cast<std::size_t>(pieces[i + k])]);
                three.push_back(loop[static_cast<std::size_t>(pieces[i + k])]);
            }
            if (length(cross(part.mesh.position(three[1]) - part.mesh.position(three[0]), part.mesh.position(three[2]) - part.mesh.position(three[0]))) > TOLERANCE * TOLERANCE)
                add(some, three);
        }
    }

    void Builder::add(const std::vector<Corner>& corners, const std::vector<Id>& loop)
    {
        Part& part = parts_.back();
        std::vector<Id> key = loop;
        std::ranges::sort(key);
        if (const auto there = part.known.find(key); there != part.known.end())
        {
            // The same once more is the other side of it, with a material of its own.
            Face& face = part.mesh.faces[there->second];
            const auto from = std::ranges::find(face.outer, loop[0]);
            const std::size_t at = static_cast<std::size_t>(from - face.outer.begin());
            if (from != face.outer.end() && face.outer[(at + face.outer.size() - 1) % face.outer.size()] == loop[1])
            {
                face.look.back = material_;
                face.look.backPlacement = placement(corners, loop, face.plane, true);
            }
            return;
        }
        const Id f = part.mesh.addFace(loop, {});
        if (f == NONE)
        {
            ++result_.skipped;
            return;
        }
        part.known[key] = f;
        Face& face = part.mesh.faces[f];
        face.look.layer = layer_;
        if (layer_ != 0)
            for (const Id e : part.mesh.faceEdges(f))
                if (part.mesh.edges[e].faces.size() == 1 && !part.drawn.contains(e))
                    part.mesh.edges[e].layer = layer_;
        face.look.front = face.look.back = material_;
        face.look.frontPlacement = placement(corners, loop, face.plane, false);
        face.look.backPlacement = placement(corners, loop, face.plane, true);
        auto& made = part.made[f];
        made.smoothing = smoothing_;
        for (std::size_t i = 0; i < loop.size(); ++i)
            if (corners[i].normal >= 0)
                made.normals.emplace_back(loop[i], normals_[static_cast<std::size_t>(corners[i].normal)]);
    }

    /// From the coordinates in the picture at the corners.
    std::optional<Placement> Builder::placement(const std::vector<Corner>& corners, const std::vector<Id>& loop, const Plane& plane, bool back)
    {
        if (material_ == NONE || result_.model.materials[material_].texture.empty())
            return std::nullopt;
        const PlaneFrame frame(plane);
        const Mesh& mesh = parts_.back().mesh;
        const auto flat = [&](std::size_t i) { return Vec2{dot(mesh.position(loop[i]), frame.u), dot(mesh.position(loop[i]), frame.v)}; };
        const auto cross2 = [](Vec2 a, Vec2 b) { return a.x * b.y - a.y * b.x; };
        std::size_t second = 0, third = 0;
        double most = 0;
        for (std::size_t i = 1; i + 1 < loop.size(); ++i)
            for (std::size_t k = i + 1; k < loop.size(); k += loop.size() > 40 ? 7 : 1)
                if (const double area = std::abs(cross2(flat(i) - flat(0), flat(k) - flat(0))); area > most)
                {
                    most = area;
                    second = i;
                    third = k;
                }
        if (most <= 0 || corners[0].texture < 0 || corners[second].texture < 0 || corners[third].texture < 0)
            return std::nullopt;
        const auto uv = [&](std::size_t i) { return textured_[static_cast<std::size_t>(corners[i].texture)]; };
        const Vec2 o = flat(0), p = flat(second) - o, q = flat(third) - o, s = uv(0), a = uv(second) - s, b = uv(third) - s;
        const double det = cross2(p, q);
        const Vec2 u{(a.x * q.y - b.x * p.y) / det, (b.x * p.x - a.x * q.x) / det}, v{(a.y * q.y - b.y * p.y) / det, (b.y * p.x - a.y * q.x) / det};
        if (std::abs(cross2(u, v)) < 1e-18)
            return std::nullopt;
        Material& material = result_.model.materials[material_];
        if (sized_.insert(material_).second)
        {
            // One tile is as large as it is where it is seen first.
            material.width = std::clamp(1 / length(u), 0.1, 1e7);
            material.height = std::clamp(1 / length(v), 0.1, 1e7);
        }
        const double w = back ? -material.width : material.width, h = material.height;
        return Placement{{u.x * w, u.y * w, (s.x - dot(u, o)) * w, v.x * h, v.y * h, (s.y - dot(v, o)) * h, 0, 0, 1}};
    }

    void Builder::addLine(Id from, Id to)
    {
        if (const Id e = parts_.back().mesh.addEdge(from, to); e != NONE)
        {
            parts_.back().drawn.insert(e);
            parts_.back().mesh.edges[e].layer = layer_;
        }
    }

    Id Builder::materialOf(const std::string& name)
    {
        if (const auto at = materials_.find(name); at != materials_.end())
            return at->second;
        Material made;
        made.name = result_.model.freeMaterialName(name.empty() ? "Material" : name);
        made.color = {200, 200, 200, 255};
        return materials_[name] = result_.model.materials.add(std::move(made));
    }

    void Builder::groups()
    {
        std::erase_if(parts_, [](const Part& part) { return part.mesh.empty(); });
        if (parts_.empty())
            throw std::runtime_error("There are no faces and no lines in this file.");
        Definition root;
        root.kind = Definition::Kind::Model;
        for (Part& part : parts_)
        {
            finish(part);
            result_.faces += part.mesh.faces.size();
            result_.edges += part.mesh.edges.size();
            if (parts_.size() == 1)
            {
                root.mesh = std::move(part.mesh);
                break;
            }
            Definition group;
            group.kind = Definition::Kind::Group;
            group.name = part.name.empty() ? "Group" : part.name;
            group.mesh = std::move(part.mesh);
            Instance one;
            one.definition = result_.model.definitions.add(std::make_shared<const Definition>(std::move(group)));
            root.instances.add(one);
        }
        result_.model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
    }

    std::optional<Bytes> Builder::file(const std::string& name)
    {
        auto data = beside_ ? beside_(name) : std::nullopt;
        if (!data && std::ranges::find(result_.missing, name) == result_.missing.end())
            result_.missing.push_back(name);
        return data;
    }

    void Builder::texture(Material& material, const std::string& name)
    {
        const auto data = file(name);
        if (!data)
            return;
        const auto picture = decodeImage(*data);
        if (!picture)
        {
            result_.missing.push_back(name);
            return;
        }
        const std::string stem = name.substr(name.find_last_of('/') + 1);
        std::string free = stem;
        for (int n = 2; result_.model.textures.contains(free) && *result_.model.textures[free] != *data; ++n)
            free = std::to_string(n) + "-" + stem;
        result_.model.textures[free] = std::make_shared<const Bytes>(*data);
        material.texture = free;
        const auto alpha = material.color.a;
        material.color = picture->mean();
        material.color.a = alpha;
    }

    bool Builder::lieAlike(const Mesh& mesh, Id a, Id b) const
    {
        const Face &p = mesh.faces[a], &q = mesh.faces[b];
        if (p.look.front != q.look.front || p.look.back != q.look.back || p.look.layer != q.look.layer)
            return false;
        for (const bool back : {false, true})
        {
            const auto &one = back ? p.look.backPlacement : p.look.frontPlacement, &other = back ? q.look.backPlacement : q.look.frontPlacement;
            if (one.has_value() != other.has_value())
                return false;
            if (!one)
                continue;
            const Material& material = result_.model.materials[back ? p.look.back : p.look.front];
            for (const Id v : q.outer)
            {
                const auto at = [&](const Placement& placement, const Plane& plane) {
                    const Vec2 there = placement.at(onPlane(PlaneFrame(plane), mesh.position(v)));
                    return Vec2{there.x / material.width, there.y / material.height};
                };
                if (length(at(*one, p.plane) - at(*other, q.plane)) > 0.002)
                    return false;
            }
        }
        return true;
    }

    void Builder::finish(Part& part) const
    {
        Mesh& mesh = part.mesh;
        std::vector<Id> inside;
        for (const Id e : mesh.edges.ids())
        {
            Edge& edge = mesh.edges[e];
            if (edge.faces.size() != 2)
                continue;
            const Id a = edge.faces[0], b = edge.faces[1];
            const Face &p = mesh.faces[a], &q = mesh.faces[b];
            const double turn = dot(p.plane.normal, q.plane.normal);
            if (turn > 0 && p.plane.coincides(q.plane, mesh.position(edge.a)) && p.plane.contains(mesh.position(edge.b)) && q.plane.contains(mesh.position(edge.b)))
            {
                if (merge_ && !part.drawn.contains(e) && lieAlike(mesh, a, b))
                    inside.push_back(e);
                continue;
            }
            // Round where both faces have the same direction of light at the edge.
            const auto &m = part.made[a], &n = part.made[b];
            const auto at = [](const Part::Made& made, Id v) -> std::optional<Vec3> {
                const auto one = std::ranges::find(made.normals, v, &std::pair<Id, Vec3>::first);
                return one == made.normals.end() ? std::nullopt : std::optional(one->second);
            };
            const auto alike = [&](Id v) {
                const auto x = at(m, v), y = at(n, v);
                return x && y && dot(*x, *y) > 0.9999;
            };
            const bool round = m.normals.empty() || n.normals.empty() ? (manySmoothings_ ? (m.smoothing & n.smoothing) != 0 : m.smoothing != 0 && m.smoothing == n.smoothing) && turn > 0.5 : alike(edge.a) && alike(edge.b);
            edge.soft = edge.smooth = round;
        }
        join(mesh, inside);
        for (const Id v : mesh.vertices.ids().list())
            if (mesh.vertices.has(v) && mesh.vertices[v].edges.empty())
                mesh.dropLooseVertex(v);
    }

    /// Makes one face of those between which these edges lie. Every group of faces is looked at by itself, so that it
    /// goes as fast for a large file as for a small one.
    void Builder::join(Mesh& mesh, const std::vector<Id>& inside)
    {
        std::unordered_map<Id, Id> parent;
        const auto root = [&](Id f) {
            Id top = f;
            for (auto at = parent.find(top); at != parent.end() && at->second != top; at = parent.find(top))
                top = at->second;
            parent[f] = top;
            return top;
        };
        for (const Id e : inside)
        {
            const Id a = root(mesh.edges[e].faces[0]), b = root(mesh.edges[e].faces[1]);
            parent[a] = b;
            parent.try_emplace(b, b);
        }
        std::map<Id, std::vector<Id>> groups;
        std::vector<Id> members;
        for (const auto& [f, _] : parent)
            members.push_back(f);
        std::ranges::sort(members);
        for (const Id f : members)
            groups[root(f)].push_back(f);
        std::set<Id> corners;
        std::vector<Id> again;
        for (const auto& [top, faces] : groups)
        {
            // What remains of the borders when the lines go that are passed in both directions.
            std::set<std::pair<Id, Id>> lines;
            std::vector<Id> gone;
            for (const Id f : faces)
                for (std::size_t i = 0; i < mesh.faces[f].outer.size(); ++i)
                {
                    const Loop& loop = mesh.faces[f].outer;
                    const Id a = loop[i], b = loop[(i + 1) % loop.size()];
                    if (lines.erase({b, a}) == 0)
                        lines.insert({a, b});
                    else
                        gone.push_back(mesh.findEdge(a, b));
                }
            // Where another face stands on a line in the middle, the line stays. What is joined ends before it.
            std::set<Id> feet;
            for (const Id e : gone)
                if (e != NONE && std::ranges::any_of(mesh.edges[e].faces, [&](Id f) { return !std::ranges::binary_search(faces, f); }))
                    feet.insert({mesh.edges[e].a, mesh.edges[e].b});
            if (!feet.empty())
            {
                for (const Id e : inside)
                    if (mesh.edges.has(e) && !mesh.edges[e].faces.empty() && root(mesh.edges[e].faces[0]) == top && !feet.contains(mesh.edges[e].a) && !feet.contains(mesh.edges[e].b))
                        again.push_back(e);
                continue;
            }
            std::map<Id, Id> next;
            for (const auto& [a, b] : lines)
                next[a] = b;
            if (next.size() != lines.size())
                continue; // it touches itself at a corner, and stays in pieces
            const PlaneFrame frame(mesh.faces[faces.front()].plane);
            std::vector<Loop> holes;
            Loop outer;
            bool clear = true;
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
                loop.pop_back(); // it ends where it began
                double area = 0;
                for (std::size_t i = 0; i < loop.size(); ++i)
                {
                    const Vec2 a = frame.to2D(mesh.position(loop[i])), b = frame.to2D(mesh.position(loop[(i + 1) % loop.size()]));
                    area += a.x * b.y - a.y * b.x;
                }
                if (area < 0)
                    holes.push_back(std::move(loop));
                else if (outer.empty())
                    outer = std::move(loop);
                else
                    clear = false;
            }
            if (!clear || outer.size() < 3)
                continue;
            const Face like = mesh.faces[faces.front()];
            const auto off = [&](const Loop& loop) { return std::ranges::any_of(loop, [&](Id v) { return !like.plane.contains(mesh.position(v)); }); };
            if (off(outer) || std::ranges::any_of(holes, off))
                continue; // nearly flat from piece to piece, but not as a whole
            for (const Id f : faces)
                mesh.removeFace(f);
            for (const Id e : gone)
                if (mesh.edges.has(e))
                    mesh.removeEdge(e);
            corners.insert(outer.begin(), outer.end());
            for (const Loop& hole : holes)
                corners.insert(hole.begin(), hole.end());
            if (const Id made = mesh.addFace(outer, holes, like.look); made != NONE)
                mesh.faces[made].plane = like.plane;
        }
        for (const Id v : corners)
            if (mesh.vertices.has(v))
                (void)mesh.heal(v);
        // Fewer each time, as at least the lines at the feet are left out.
        std::erase_if(again, [&](Id e) { return !mesh.edges.has(e) || mesh.edges[e].faces.size() != 2; });
        if (!again.empty())
            join(mesh, again);
    }
}
