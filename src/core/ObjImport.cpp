// SPDX-License-Identifier: MIT
#include "core/ObjImport.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <unordered_map>

#include "core/Image.hpp"

namespace sketch::imports
{
    namespace
    {
        constexpr double FARTHEST = 1e9; ///< millimetres; beyond that numbers are none that somebody has drawn

        std::string_view trimmed(std::string_view s)
        {
            const auto from = s.find_first_not_of(" \t\r");
            return from == std::string_view::npos ? std::string_view{} : s.substr(from, s.find_last_not_of(" \t\r") - from + 1);
        }
        /// Takes the next word off a line.
        std::string_view word(std::string_view& line)
        {
            line = trimmed(line);
            const auto end = std::min(line.find_first_of(" \t"), line.size());
            const std::string_view first = line.substr(0, end);
            line = trimmed(line.substr(end));
            return first;
        }
        double number(std::string_view text, double otherwise = 0)
        {
            if (text.starts_with('+'))
                text.remove_prefix(1);
            double value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            return error == std::errc{} && std::isfinite(value) ? value : otherwise;
        }
        /// Calls back for every line that is not empty; one that ends with a backslash goes on with the next.
        void eachLine(const Bytes& data, const std::function<void(std::string_view)>& what)
        {
            const std::string_view all(reinterpret_cast<const char*>(data.data()), data.size());
            std::string joined;
            for (std::size_t at = 0; at < all.size();)
            {
                const auto end = std::min(all.find('\n', at), all.size());
                std::string_view line = trimmed(all.substr(at, end - at));
                at = end + 1;
                if (line.ends_with('\\'))
                {
                    joined += std::string(line.substr(0, line.size() - 1)) + " ";
                    continue;
                }
                if (!joined.empty())
                {
                    joined += line;
                    what(trimmed(joined));
                    joined.clear();
                }
                else if (!line.empty() && line.front() != '#')
                    what(line);
            }
        }

        struct Corner
        {
            int place = -1, texture = -1, normal = -1;
        };

        /// One object of the file.
        struct Part
        {
            std::string name;
            Mesh mesh;
            std::unordered_map<int, Id> vertexOf; ///< by the number in the file
            std::map<std::tuple<long long, long long, long long>, std::vector<Id>> near;
            struct Made
            {
                std::vector<std::pair<Id, Vec3>> normals; ///< of the file, at the vertices
                int smoothing = 0;
            };
            std::map<Id, Made> made;
            std::map<std::vector<Id>, Id> known; ///< faces by their sorted vertices
        };

        class Reader
        {
        public:
            Reader(const ObjOptions& options, const std::function<std::optional<Bytes>(const std::string&)>& beside) : options_(options), beside_(beside) {}

            Imported read(const Bytes& data)
            {
                parts_.emplace_back();
                eachLine(data, [&](std::string_view line) { take(line); });
                std::erase_if(parts_, [](const Part& part) { return part.mesh.empty(); });
                if (parts_.empty())
                    throw std::runtime_error("There are no faces and no lines in this file.");
                Definition root;
                root.kind = Definition::Kind::Model;
                for (Part& part : parts_)
                {
                    finish(part);
                    result_.faces += part.mesh.faces.size();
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
                return std::move(result_);
            }

        private:
            void take(std::string_view line)
            {
                const std::string_view what = word(line);
                if (what == "v")
                {
                    Vec3 p;
                    for (double* const at : {&p.x, &p.y, &p.z})
                        *at = number(word(line)) * options_.unit;
                    if (std::max({std::abs(p.x), std::abs(p.y), std::abs(p.z)}) > FARTHEST)
                        throw std::runtime_error("The model would be larger than 1000 km. Choose a smaller unit.");
                    places_.push_back(turned(p));
                }
                else if (what == "vt")
                {
                    const double u = number(word(line));
                    textured_.push_back({u, number(word(line))});
                }
                else if (what == "vn")
                {
                    Vec3 n;
                    for (double* const at : {&n.x, &n.y, &n.z})
                        *at = number(word(line));
                    normals_.push_back(normalized(turned(n)));
                }
                else if (what == "f")
                    face(line);
                else if (what == "l")
                {
                    Id before = NONE;
                    while (!line.empty())
                    {
                        const Id v = vertex(corner(word(line)).place);
                        if (before != NONE && v != NONE && before != v)
                            (void)parts_.back().mesh.addEdge(before, v);
                        before = v;
                    }
                }
                else if (what == "o" || what == "g")
                {
                    // Many programs write both for the same thing.
                    if (parts_.back().mesh.empty())
                        parts_.pop_back();
                    parts_.emplace_back().name = std::string(line);
                }
                else if (what == "s")
                    smoothing_ = line == "off" ? 0 : static_cast<int>(number(line));
                else if (what == "usemtl")
                    material_ = materialOf(std::string(line));
                else if (what == "mtllib")
                    library(std::string(line));
            }

            [[nodiscard]] Vec3 turned(Vec3 v) const { return options_.yUp ? Vec3{v.x, -v.z, v.y} : v; }

            Corner corner(std::string_view text) const
            {
                Corner result;
                const std::array<std::pair<int*, std::size_t>, 3> fields{{{&result.place, places_.size()}, {&result.texture, textured_.size()}, {&result.normal, normals_.size()}}};
                for (const auto& [field, count] : fields)
                {
                    const auto end = std::min(text.find('/'), text.size());
                    int n = 0;
                    if (const auto [_, error] = std::from_chars(text.data(), text.data() + end, n); error == std::errc{} && n != 0)
                    {
                        // Counted from 1, or backwards from the last one so far.
                        const long long at = n > 0 ? n - 1LL : static_cast<long long>(count) + n;
                        if (at >= 0 && at < static_cast<long long>(count))
                            *field = static_cast<int>(at);
                    }
                    text = end < text.size() ? text.substr(end + 1) : std::string_view{};
                }
                return result;
            }

            /// The vertex of the present part at one of the file's places; places that are the same for the model are one.
            Id vertex(int place)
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

            void face(std::string_view line)
            {
                Part& part = parts_.back();
                std::vector<Corner> corners;
                std::vector<Id> loop;
                while (!line.empty())
                {
                    const Corner one = corner(word(line));
                    const Id v = vertex(one.place);
                    if (v == NONE)
                        throw std::runtime_error("The file is damaged: a face has a corner that is nowhere.");
                    if (!loop.empty() && (loop.back() == v || (loop.front() == v && line.empty())))
                        continue;
                    corners.push_back(one);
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

            void add(const std::vector<Corner>& corners, const std::vector<Id>& loop)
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
            std::optional<std::array<double, 6>> placement(const std::vector<Corner>& corners, const std::vector<Id>& loop, const Plane& plane, bool back)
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
                return std::array<double, 6>{u.x * w, u.y * w, (s.x - dot(u, o)) * w, v.x * h, v.y * h, (s.y - dot(v, o)) * h};
            }

            Id materialOf(const std::string& name)
            {
                if (const auto at = materials_.find(name); at != materials_.end())
                    return at->second;
                Material made;
                made.name = result_.model.freeMaterialName(name.empty() ? "Material" : name);
                made.color = {200, 200, 200, 255};
                return materials_[name] = result_.model.materials.add(std::move(made));
            }

            std::optional<Bytes> file(const std::string& name)
            {
                auto data = beside_ ? beside_(name) : std::nullopt;
                if (!data && std::ranges::find(result_.missing, name) == result_.missing.end())
                    result_.missing.push_back(name);
                return data;
            }

            void library(const std::string& name)
            {
                const auto data = file(name);
                if (!data)
                    return;
                Id now = NONE;
                eachLine(*data, [&](std::string_view line) {
                    const std::string_view what = word(line);
                    if (what == "newmtl")
                    {
                        now = materialOf(std::string(line));
                        return;
                    }
                    if (now == NONE)
                        return;
                    Material& material = result_.model.materials[now];
                    const auto part = [](double v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
                    if (what == "Kd" && material.texture.empty())
                    {
                        const double r = number(word(line)), g = number(word(line), r), b = number(word(line), r);
                        material.color = {part(r), part(g), part(b), material.color.a};
                    }
                    else if (what == "d" || what == "Tr")
                    {
                        std::string_view value = word(line);
                        if (value == "-halo")
                            value = word(line);
                        material.color.a = part(what == "d" ? number(value, 1) : 1 - number(value));
                    }
                    else if (what == "map_Kd")
                    {
                        // Options come first; a name may have spaces if there are none.
                        std::string picture(line);
                        if (picture.starts_with('-'))
                            picture = picture.substr(picture.find_last_of(" \t") + 1);
                        std::ranges::replace(picture, '\\', '/');
                        texture(material, picture);
                    }
                });
            }

            void texture(Material& material, const std::string& name)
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

            [[nodiscard]] bool lieAlike(const Mesh& mesh, Id a, Id b) const
            {
                const Face &p = mesh.faces[a], &q = mesh.faces[b];
                if (p.look.front != q.look.front || p.look.back != q.look.back)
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
                        const auto at = [&](const std::array<double, 6>& m, const Plane& plane) {
                            const PlaneFrame frame(plane);
                            const double x = dot(mesh.position(v), frame.u), y = dot(mesh.position(v), frame.v);
                            return Vec2{(m[0] * x + m[1] * y + m[2]) / material.width, (m[3] * x + m[4] * y + m[5]) / material.height};
                        };
                        if (length(at(*one, p.plane) - at(*other, q.plane)) > 0.002)
                            return false;
                    }
                }
                return true;
            }

            void finish(Part& part) const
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
                        if (options_.merge && lieAlike(mesh, a, b))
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
                    const bool round = m.normals.empty() || n.normals.empty() ? m.smoothing != 0 && m.smoothing == n.smoothing && turn > 0.5 : alike(edge.a) && alike(edge.b);
                    edge.soft = edge.smooth = round;
                }
                join(mesh, inside);
                for (const Id v : mesh.vertices.ids().list())
                    if (mesh.vertices.has(v) && mesh.vertices[v].edges.empty())
                        mesh.dropLooseVertex(v);
            }

            /// Makes one face of those between which these edges lie. Every group of faces is looked at by itself, so that it
            /// goes as fast for a large file as for a small one.
            static void join(Mesh& mesh, const std::vector<Id>& inside)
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
                for (const auto& [_, faces] : groups)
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
            }

            const ObjOptions options_;
            const std::function<std::optional<Bytes>(const std::string&)>& beside_;
            Imported result_;
            std::vector<Part> parts_;
            std::vector<Vec3> places_, normals_;
            std::vector<Vec2> textured_;
            std::map<std::string, Id> materials_;
            std::set<Id> sized_;
            Id material_ = NONE;
            int smoothing_ = 0;
        };
    }

    Imported fromObj(const Bytes& data, const ObjOptions& options, const std::function<std::optional<Bytes>(const std::string& name)>& beside)
    {
        if (!(options.unit > 0))
            throw std::runtime_error("The unit has to be larger than nothing.");
        return Reader(options, beside).read(data);
    }
}
