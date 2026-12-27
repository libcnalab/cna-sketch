// SPDX-License-Identifier: MIT
#include <algorithm>
#include <charconv>
#include <cmath>
#include <numbers>
#include <stdexcept>

#include "core/ImportBuilder.hpp"
#include "core/Xml.hpp"

namespace sketch::imports
{
    namespace
    {
        constexpr int DEEPEST = 60;

        /// Numbers with blanks between them; what is none counts as 0.
        template <typename T>
        std::vector<T> numbersIn(std::string_view text)
        {
            std::vector<T> all;
            for (;;)
            {
                const auto from = text.find_first_not_of(" \t\r\n");
                if (from == std::string_view::npos)
                    return all;
                text.remove_prefix(from);
                const auto size = std::min(text.find_first_of(" \t\r\n"), text.size());
                std::string_view one = text.substr(0, size);
                if (one.starts_with('+'))
                    one.remove_prefix(1);
                T value{};
                const auto [_, error] = std::from_chars(one.data(), one.data() + one.size(), value);
                if (error != std::errc{})
                    value = T{};
                if constexpr (std::is_floating_point_v<T>)
                    if (!std::isfinite(value))
                        value = 0;
                all.push_back(value);
                text.remove_prefix(size);
            }
        }
        std::string trimmed(std::string_view s)
        {
            const auto from = s.find_first_not_of(" \t\r\n");
            return from == std::string_view::npos ? std::string{} : std::string(s.substr(from, s.find_last_not_of(" \t\r\n") - from + 1));
        }
        /// The name of a file as it is written in a URI, relative to the document if it can be.
        std::string fileOf(std::string_view uri)
        {
            for (const std::string_view scheme : {"file:///", "file://", "file:"})
                if (uri.starts_with(scheme))
                {
                    uri.remove_prefix(scheme.size());
                    // A drive follows, or the root of the file system.
                    if (scheme == "file:///" && !(uri.size() > 1 && uri[1] == ':'))
                        return fileOf("/" + std::string(uri));
                    break;
                }
            std::string name;
            for (std::size_t i = 0; i < uri.size(); ++i)
            {
                int code = 0;
                if (uri[i] == '%' && i + 2 < uri.size() && std::from_chars(uri.data() + i + 1, uri.data() + i + 3, code, 16).ptr == uri.data() + i + 3 && code > 0)
                {
                    name += static_cast<char>(code);
                    i += 2;
                }
                else
                    name += uri[i] == '\\' ? '/' : uri[i];
            }
            while (name.starts_with("./"))
                name.erase(0, 2);
            return name;
        }

        class Reader final : Builder
        {
        public:
            Reader(bool merge, const std::function<std::optional<Bytes>(const std::string&)>& beside) : Builder(merge, beside) {}

            Imported read(const Bytes& data)
            {
                file_ = Xml::parse({reinterpret_cast<const char*>(data.data()), data.size()});
                if (file_.name != "COLLADA")
                    throw std::runtime_error("This is no COLLADA file.");
                index(file_);
                measure();

                const Xml* shown = nullptr;
                if (const Xml* scene = file_.find("scene/instance_visual_scene"))
                    shown = target(*scene, "url");
                if (shown == nullptr)
                    shown = file_.find("library_visual_scenes/visual_scene");
                if (shown == nullptr)
                    throw std::runtime_error("There is no scene in this file.");

                Definition root;
                fill(root, *shown, 0);
                // A single group that stands for the whole model is the model itself.
                while (root.mesh.empty() && root.instances.size() == 1)
                {
                    const Instance only = root.instances[*root.instances.ids().begin()];
                    const Definition& inside = result_.model.definition(only.definition);
                    if (inside.kind != Definition::Kind::Group || !only.at.isIdentity())
                        break;
                    Definition next = inside;
                    root.mesh = next.mesh;
                    root.instances = next.instances;
                }
                root.kind = Definition::Kind::Model;
                root.touch();
                if (root.mesh.empty() && root.instances.empty())
                    throw std::runtime_error("There are no faces and no lines in this file.");
                result_.model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
                tidy();
                return std::move(result_);
            }

        private:
            void index(const Xml& at)
            {
                if (const std::string id = at.attribute("id"); !id.empty())
                    ids_.try_emplace(id, &at);
                for (const Xml& one : at.children)
                    index(one);
            }
            /// What a reference within the file is about, or nullptr.
            const Xml* target(const Xml& from, std::string_view attribute) const { return byId(from.attribute(attribute)); }
            const Xml* byId(std::string_view reference) const
            {
                const auto at = ids_.find(std::string(reference.starts_with('#') ? reference.substr(1) : reference));
                return at == ids_.end() ? nullptr : at->second;
            }

            void measure()
            {
                double unit = 1000;
                if (const Xml* one = file_.find("asset/unit"))
                    if (const auto metres = numbersIn<double>(one->attribute("meter")); !metres.empty() && metres[0] > 0)
                        unit = metres[0] * 1000;
                // Some programs write it with the seven digits of a small number.
                for (const double usual : {1.0, 10.0, 25.4, 304.8, 914.4, 1000.0})
                    if (std::abs(unit - usual) < 1e-6 * usual)
                        unit = usual;
                const Xml* up = file_.find("asset/up_axis");
                const std::string axis = up == nullptr ? "Y_UP" : trimmed(up->text);
                if (axis == "X_UP")
                    turn_ = {Z_AXIS, -X_AXIS, -Y_AXIS, {}};
                else if (axis != "Z_UP")
                    turn_ = {X_AXIS, Z_AXIS, -Y_AXIS, {}};
                toModel_ = {turn_.x * unit, turn_.y * unit, turn_.z * unit, {}};
                toFile_ = toModel_.inverse();
            }

            // ---- nodes -----------------------------------------------------------------------------

            /// The matrices of a node one after the other, in the coordinates of the model.
            [[nodiscard]] Transform placeOf(const Xml& node) const
            {
                Transform at;
                for (const Xml& one : node.children)
                {
                    const auto n = one.name == "matrix" || one.name == "translate" || one.name == "rotate" || one.name == "scale" ? numbersIn<double>(one.text) : std::vector<double>{};
                    if (one.name == "matrix" && n.size() >= 12)
                        at = at * Transform{{n[0], n[4], n[8]}, {n[1], n[5], n[9]}, {n[2], n[6], n[10]}, {n[3], n[7], n[11]}};
                    else if (one.name == "translate" && n.size() >= 3)
                        at = at * Transform::translation({n[0], n[1], n[2]});
                    else if (one.name == "scale" && n.size() >= 3)
                        at = at * Transform{{n[0], 0, 0}, {0, n[1], 0}, {0, 0, n[2]}, {}};
                    else if (one.name == "rotate" && n.size() >= 4 && length(Vec3{n[0], n[1], n[2]}) > 1e-12)
                        at = at * Transform::rotation({}, normalized(Vec3{n[0], n[1], n[2]}), n[3] * std::numbers::pi / 180);
                }
                if (at.isIdentity())
                    return at;
                return tidied(toModel_ * at * toFile_);
            }
            /// Takes away what is left by numbers that were rounded in the file.
            static Transform tidied(Transform t)
            {
                for (Vec3* const v : {&t.x, &t.y, &t.z})
                    for (double* const n : {&v->x, &v->y, &v->z})
                        if (std::abs(*n - std::round(*n)) < 1e-9)
                            *n = std::round(*n);
                return t;
            }

            /// The name that somebody gave: names in these files may have no blanks, so that some have it once more.
            static std::string nameOf(const Xml& one, std::string_view otherwise = {})
            {
                for (const Xml& extra : one.children)
                    if (extra.name == "extra")
                        for (const Xml& technique : extra.children)
                            if (const Xml* name = technique.attribute("profile") == "CNA_SKETCH" ? technique.child("name") : nullptr)
                                return trimmed(name->text);
                const std::string name = trimmed(one.attribute("name", otherwise));
                // SketchUp counts those that have none.
                if (name.starts_with("instance_") && name.size() > 9 && std::ranges::all_of(name.substr(9), [](char c) { return c >= '0' && c <= '9'; }))
                    return {};
                return name;
            }

            static bool isShape(const Xml& one) { return one.name == "instance_geometry" || one.name == "instance_controller"; }

            /// Puts what is in a node or a scene into a definition.
            void fill(Definition& into, const Xml& node, int deep)
            {
                if (const Id shape = shapeOf(node); shape != NONE)
                    into.mesh = result_.model.definition(shape).mesh;
                for (const Xml& one : node.children)
                    if (one.name == "node")
                        add(into, one, placeOf(one), nameOf(one), deep + 1, false);
                    else if (one.name == "instance_node")
                        if (const Xml* what = target(one, "url"); what != nullptr && what->name == "node")
                            add(into, *what, placeOf(*what), nameOf(one), deep + 1, true);
            }

            /// @param again whether it is one of a library, to be used as often as one likes
            void add(Definition& into, const Xml& node, const Transform& at, const std::string& name, int deep, bool again)
            {
                if (deep > DEEPEST)
                    throw std::runtime_error("The file is nested too deeply.");
                std::vector<const Xml*> parts;
                for (const Xml& one : node.children)
                    if (isShape(one) || one.name == "node" || one.name == "instance_node")
                        parts.push_back(&one);
                if (parts.empty())
                    return;
                // A node with one thing in it is only its place.
                if (std::ranges::all_of(parts, [](const Xml* one) { return isShape(*one); }))
                {
                    if (const Id shape = shapeOf(node); shape != NONE)
                    {
                        if (again)
                            shared_.insert(shape);
                        put(into, shape, at, name);
                    }
                    return;
                }
                if (parts.size() == 1 && parts[0]->name == "instance_node")
                {
                    if (const Xml* what = target(*parts[0], "url"); what != nullptr && what->name == "node")
                        add(into, *what, at * placeOf(*what), name, deep + 1, true);
                    return;
                }
                const auto [known, fresh] = nodes_.try_emplace(&node, NONE);
                if (fresh)
                {
                    if (!busy_.insert(&node).second)
                        return;
                    Definition made;
                    made.kind = Definition::Kind::Group;
                    made.name = nameOf(node, node.attribute("id"));
                    fill(made, node, deep);
                    busy_.erase(&node);
                    if (made.mesh.empty() && made.instances.empty())
                        return;
                    const Id id = result_.model.definitions.add(std::make_shared<const Definition>(std::move(made)));
                    nodes_[&node] = id;
                }
                else if (busy_.contains(&node))
                    throw std::runtime_error("The file is damaged: a part of it contains itself.");
                if (const Id id = nodes_[&node]; id != NONE)
                {
                    if (again)
                        shared_.insert(id);
                    put(into, id, at, name);
                }
            }

            void put(Definition& into, Id what, const Transform& at, const std::string& name)
            {
                const double size = std::abs(at.determinant()), whole = length(at.x) * length(at.y) * length(at.z);
                if (!(size > 1e-12) || !(size > 1e-9 * whole) || !(length(at.t) < FARTHEST))
                {
                    ++result_.skipped; // flat, or nowhere
                    return;
                }
                Instance one;
                one.definition = what;
                one.at = at;
                one.name = name;
                into.instances.add(one);
            }

            /// Drops what is used nowhere and makes components of what is used several times.
            void tidy()
            {
                Model& model = result_.model;
                std::map<Id, std::size_t> used;
                std::vector<Id> open{Model::ROOT};
                std::set<Id> seen{Model::ROOT};
                while (!open.empty())
                {
                    const Definition& d = model.definition(open.back());
                    open.pop_back();
                    result_.faces += d.mesh.faces.size();
                    result_.edges += d.mesh.edges.size();
                    for (const Id i : d.instances.ids())
                    {
                        const Id what = d.instances[i].definition;
                        ++used[what];
                        if (seen.insert(what).second)
                            open.push_back(what);
                    }
                }
                std::set<std::string> taken;
                for (const Id id : model.definitions.ids().list())
                {
                    if (id == Model::ROOT)
                        continue;
                    if (!used.contains(id))
                    {
                        model.definitions.remove(id);
                        continue;
                    }
                    Definition changed = model.definition(id);
                    changed.kind = used[id] > 1 || shared_.contains(id) ? Definition::Kind::Component : Definition::Kind::Group;
                    const std::string wanted = changed.name.empty() ? changed.kind == Definition::Kind::Component ? "Component" : "Group" : changed.name;
                    changed.name = wanted;
                    if (changed.kind == Definition::Kind::Component)
                        for (int n = 2; !taken.insert(changed.name).second; ++n)
                            changed.name = wanted + "#" + std::to_string(n);
                    changed.touch();
                    model.definitions[id] = std::make_shared<const Definition>(std::move(changed));
                }
            }

            // ---- shapes ----------------------------------------------------------------------------

            /// The definition for all geometries of a node with their materials, or NONE if there is nothing in them. They are one mesh:
            /// SketchUp makes a geometry of every few faces.
            Id shapeOf(const Xml& node)
            {
                struct Use
                {
                    const Xml *geometry, *mesh;
                    std::map<std::string, std::string> materials; // from the names in the geometry to those in the library
                };
                std::vector<Use> uses;
                std::string key;
                for (const Xml& use : node.children)
                {
                    if (!isShape(use))
                        continue;
                    const Xml* geometry = target(use, "url");
                    // What a skin is laid around stands as it was drawn.
                    for (int i = 0; i < 4 && geometry != nullptr && geometry->name == "controller"; ++i)
                    {
                        const Xml* skin = geometry->child("skin");
                        geometry = skin == nullptr ? nullptr : target(*skin, "source");
                    }
                    const Xml* mesh = geometry == nullptr ? nullptr : geometry->child("mesh");
                    if (mesh == nullptr)
                        continue;
                    Use& one = uses.emplace_back(Use{geometry, mesh, {}});
                    key += "\n\n" + geometry->attribute("id");
                    if (const Xml* bound = use.find("bind_material/technique_common"))
                        for (const Xml& material : bound->children)
                            if (material.name == "instance_material")
                            {
                                one.materials[material.attribute("symbol")] = material.attribute("target");
                                key += '\n' + material.attribute("symbol") + '\n' + material.attribute("target");
                            }
                }
                if (uses.empty())
                    return NONE;
                const auto [known, fresh] = shapes_.try_emplace(key, NONE);
                if (!fresh)
                    return known->second;

                parts_.emplace_back();
                for (const Use& use : uses)
                    for (const Xml& one : use.mesh->children)
                        if (one.name == "triangles" || one.name == "polylist" || one.name == "polygons" || one.name == "trifans" || one.name == "tristrips" || one.name == "lines" || one.name == "linestrips")
                        {
                            const std::string symbol = one.attribute("material");
                            const auto bound = use.materials.find(symbol);
                            // Edges have no material of their own here.
                            material_ = symbol.empty() || one.name.starts_with("line") ? NONE : material(bound == use.materials.end() ? symbol : bound->second);
                            primitives(*use.mesh, one);
                        }
                Part part = std::move(parts_.back());
                parts_.pop_back();
                finish(part);
                if (part.mesh.empty())
                    return NONE;
                Definition made;
                made.kind = Definition::Kind::Group;
                made.name = nameOf(node);
                if (made.name.empty())
                    made.name = nameOf(*uses[0].geometry, uses[0].geometry->attribute("id"));
                made.mesh = std::move(part.mesh);
                return shapes_[key] = result_.model.definitions.add(std::make_shared<const Definition>(std::move(made)));
            }

            enum class Meaning : std::uint8_t { Place, Normal, Texture };

            /// Reads the vectors of a source once. @return the number of the first one and how many there are
            std::pair<int, int> source(const Xml* from, Meaning meaning)
            {
                if (from == nullptr)
                    return {0, 0};
                const auto [known, fresh] = sources_.try_emplace({from, meaning}, 0, 0);
                if (!fresh)
                    return known->second;
                const Xml* accessor = from->find("technique_common/accessor");
                const Xml* array = accessor == nullptr ? nullptr : target(*accessor, "source");
                if (array == nullptr)
                    array = from->child("float_array");
                if (array == nullptr)
                    return {0, 0};
                const auto values = numbersIn<double>(array->text);
                const auto whole = [&](const char* called, std::size_t otherwise) {
                    const auto n = accessor == nullptr ? std::vector<long long>{} : numbersIn<long long>(accessor->attribute(called));
                    return n.empty() || n[0] < 0 ? otherwise : static_cast<std::size_t>(n[0]);
                };
                const std::size_t parts = meaning == Meaning::Texture ? 2 : 3, stride = std::max<std::size_t>(1, whole("stride", parts)), first = whole("offset", 0);
                const std::size_t count = values.size() < first + parts ? 0 : std::min(whole("count", values.size()), (values.size() - first - parts) / stride + 1);
                const std::size_t base = meaning == Meaning::Place ? places_.size() : meaning == Meaning::Normal ? normals_.size() : textured_.size();
                for (std::size_t i = 0; i < count && stride >= parts; ++i)
                {
                    const double* const at = values.data() + first + i * stride;
                    if (meaning == Meaning::Place)
                        place(toModel_.point({at[0], at[1], at[2]}));
                    else if (meaning == Meaning::Normal)
                        normals_.push_back(normalized(turn_.vector({at[0], at[1], at[2]})));
                    else
                        textured_.push_back({at[0], at[1]});
                }
                return sources_[{from, meaning}] = {static_cast<int>(base), stride >= parts ? static_cast<int>(count) : 0};
            }

            void primitives(const Xml& mesh, const Xml& of)
            {
                struct Input
                {
                    int Corner::* field;
                    std::size_t offset;
                    std::pair<int, int> values;
                };
                std::vector<Input> inputs;
                std::size_t stride = 1;
                long long textureSet = -1;
                const auto take = [&](const Xml& input, std::size_t offset) {
                    const std::string what = input.attribute("semantic");
                    if (what == "POSITION")
                        inputs.push_back({&Corner::place, offset, source(target(input, "source"), Meaning::Place)});
                    else if (what == "NORMAL")
                        inputs.push_back({&Corner::normal, offset, source(target(input, "source"), Meaning::Normal)});
                    else if (what == "TEXCOORD")
                    {
                        const auto set = numbersIn<long long>(input.attribute("set", "0"));
                        const long long number = set.empty() ? 0 : set[0];
                        if (textureSet >= 0 && number >= textureSet)
                            return;
                        std::erase_if(inputs, [](const Input& one) { return one.field == &Corner::texture; });
                        textureSet = std::max(0LL, number);
                        inputs.push_back({&Corner::texture, offset, source(target(input, "source"), Meaning::Texture)});
                    }
                };
                for (const Xml& input : of.children)
                {
                    if (input.name != "input")
                        continue;
                    const auto n = numbersIn<long long>(input.attribute("offset", "0"));
                    const std::size_t offset = n.empty() || n[0] < 0 || n[0] > 1000 ? 0 : static_cast<std::size_t>(n[0]);
                    stride = std::max(stride, offset + 1);
                    if (input.attribute("semantic") != "VERTEX")
                    {
                        take(input, offset);
                        continue;
                    }
                    const Xml* vertices = target(input, "source");
                    if (vertices == nullptr)
                        vertices = mesh.child("vertices");
                    if (vertices != nullptr)
                        for (const Xml& one : vertices->children)
                            if (one.name == "input")
                                take(one, offset);
                }

                const auto cornersOf = [&](const Xml& p) {
                    const auto n = numbersIn<int>(p.text);
                    std::vector<Corner> all(n.size() / stride);
                    for (std::size_t i = 0; i < all.size(); ++i)
                        for (const Input& input : inputs)
                            if (const int index = n[i * stride + input.offset]; index >= 0 && index < input.values.second)
                                all[i].*input.field = input.values.first + index;
                    return all;
                };
                const auto slice = [](const std::vector<Corner>& all, std::size_t from, std::size_t size) {
                    return std::vector<Corner>(all.begin() + static_cast<std::ptrdiff_t>(from), all.begin() + static_cast<std::ptrdiff_t>(from + size));
                };

                std::vector<std::size_t> sizes;
                if (of.name == "polylist")
                    if (const Xml* counts = of.child("vcount"))
                        for (const long long n : numbersIn<long long>(counts->text))
                            sizes.push_back(n < 0 ? 0 : static_cast<std::size_t>(n));
                std::size_t next = 0;
                for (const Xml& one : of.children)
                {
                    if (one.name == "ph")
                    {
                        withHoles(one, cornersOf);
                        continue;
                    }
                    if (one.name != "p")
                        continue;
                    const auto all = cornersOf(one);
                    if (of.name == "triangles")
                        for (std::size_t i = 0; i + 3 <= all.size(); i += 3)
                            addPolygon(slice(all, i, 3));
                    else if (of.name == "polylist")
                        for (std::size_t i = 0; next < sizes.size() && i + sizes[next] <= all.size(); ++next)
                        {
                            if (sizes[next] > 0)
                                addPolygon(slice(all, i, sizes[next]));
                            i += sizes[next];
                        }
                    else if (of.name == "polygons")
                    {
                        if (!all.empty())
                            addPolygon(all);
                    }
                    else if (of.name == "trifans")
                        for (std::size_t i = 1; i + 1 < all.size(); ++i)
                            addPolygon({all[0], all[i], all[i + 1]});
                    else if (of.name == "tristrips")
                        for (std::size_t i = 0; i + 2 < all.size(); ++i)
                            addPolygon({all[i], all[i + 1 + i % 2], all[i + 2 - i % 2]});
                    else
                        for (std::size_t i = 0; i + 1 < all.size(); i += of.name == "lines" ? 2 : 1)
                            line(all[i], all[i + 1]);
                }
            }

            void line(const Corner& from, const Corner& to)
            {
                if (const Id a = vertex(from.place), b = vertex(to.place); a != NONE && b != NONE && a != b)
                    addLine(a, b);
            }

            template <typename CornersOf>
            void withHoles(const Xml& polygon, const CornersOf& cornersOf)
            {
                const Xml* outside = polygon.child("p");
                if (outside == nullptr)
                    return;
                std::vector<Corner> all = cornersOf(*outside);
                const auto at = [&](const Corner& corner) {
                    if (corner.place < 0)
                        throw std::runtime_error("The file is damaged: a face has a corner that is nowhere.");
                    return places_[static_cast<std::size_t>(corner.place)];
                };
                std::vector<Vec3> points;
                for (const Corner& corner : all)
                    points.push_back(at(corner));
                const Vec3 normal = loopNormal(points);
                if (all.size() < 3 || length(normal) <= TOLERANCE * TOLERANCE)
                {
                    ++result_.skipped;
                    return;
                }
                const PlaneFrame frame(Plane::through(points[0], normal));
                std::vector<Vec2> outer;
                for (const Vec3 p : points)
                    outer.push_back(frame.to2D(p));
                std::vector<std::vector<Vec2>> holes;
                for (const Xml& one : polygon.children)
                    if (one.name == "h")
                        if (const auto corners = cornersOf(one); corners.size() >= 3)
                        {
                            auto& hole = holes.emplace_back();
                            for (const Corner& corner : corners)
                                hole.push_back(frame.to2D(at(corner)));
                            all.insert(all.end(), corners.begin(), corners.end());
                        }
                const auto pieces = triangulate(outer, holes);
                for (std::size_t i = 0; i + 2 < pieces.size(); i += 3)
                    addPolygon({all[static_cast<std::size_t>(pieces[i])], all[static_cast<std::size_t>(pieces[i + 1])], all[static_cast<std::size_t>(pieces[i + 2])]});
            }

            // ---- materials -------------------------------------------------------------------------

            Id material(const std::string& reference)
            {
                const std::string id = reference.starts_with('#') ? reference.substr(1) : reference;
                if (const auto known = painted_.find(id); known != painted_.end())
                    return known->second;
                const Xml* one = byId(id);
                // So SketchUp calls what nobody has painted.
                if (const Xml* tool = file_.find("asset/contributor/authoring_tool"); one != nullptr && tool != nullptr && trimmed(tool->text).starts_with("SketchUp") && one->attribute("name") == "material")
                    return painted_[id] = NONE;
                const Id made = [&] {
                    if (one == nullptr)
                        return materialOf(id);
                    const std::string name = nameOf(*one, id);
                    return materialOf(named_.insert(name).second ? name : name + " " + id); // two of one name are two
                }();
                painted_[id] = made;
                const Xml* use = one == nullptr ? nullptr : one->child("instance_effect");
                const Xml* effect = use == nullptr ? nullptr : target(*use, "url");
                const Xml* profile = effect == nullptr ? nullptr : effect->child("profile_COMMON");
                const Xml* technique = profile == nullptr ? nullptr : profile->child("technique");
                if (technique == nullptr)
                    return made;
                for (const Xml& shader : technique->children)
                    if (shader.name == "lambert" || shader.name == "phong" || shader.name == "blinn" || shader.name == "constant")
                    {
                        Material& to = result_.model.materials[made];
                        const auto part = [](double v) { return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0, 1.0) * 255)); };
                        const Xml* paint = shader.child(shader.name == "constant" && shader.child("diffuse") == nullptr ? "emission" : "diffuse");
                        const auto color = paint == nullptr || paint->child("color") == nullptr ? std::vector<double>{} : numbersIn<double>(paint->child("color")->text);
                        if (color.size() >= 3)
                            to.color = {part(color[0]), part(color[1]), part(color[2]), 255};
                        to.color.a = part(opacity(shader));
                        if (const Xml* sheet = paint == nullptr ? nullptr : paint->child("texture"))
                            if (const std::string file = picture(*effect, sheet->attribute("texture")); !file.empty())
                                texture(to, file);
                    }
                return made;
            }

            static double opacity(const Xml& shader)
            {
                const Xml *clear = shader.child("transparent"), *amount = shader.child("transparency");
                if (clear == nullptr && amount == nullptr)
                    return 1;
                double much = 1;
                if (const Xml* number = amount == nullptr ? nullptr : amount->child("float"))
                    if (const auto n = numbersIn<double>(number->text); !n.empty())
                        much = n[0];
                std::vector<double> color;
                if (clear != nullptr && clear->child("color") != nullptr)
                    color = numbersIn<double>(clear->child("color")->text);
                color.resize(4, 1);
                if (clear != nullptr && clear->attribute("opaque") == "RGB_ZERO")
                    return 1 - (0.212671 * color[0] + 0.71516 * color[1] + 0.072169 * color[2]) * much;
                return color[3] * much;
            }

            /// The file of a texture: by way of a sampler and a surface, or an image at once.
            std::string picture(const Xml& effect, const std::string& reference) const
            {
                std::string at = reference;
                const auto parameter = [&](const std::string& sid) -> const Xml* {
                    for (const Xml* owner : {effect.child("profile_COMMON"), &effect})
                        if (owner != nullptr)
                            for (const Xml& one : owner->children)
                                if (one.name == "newparam" && one.attribute("sid") == sid)
                                    return &one;
                    return nullptr;
                };
                if (const Xml* found = parameter(at); found != nullptr && found->child("sampler2D") != nullptr)
                {
                    if (const Xml* image = found->find("sampler2D/instance_image"))
                        at = image->attribute("url");
                    else if (const Xml* source = found->find("sampler2D/source"))
                        at = trimmed(source->text);
                }
                if (const Xml* found = parameter(at); found != nullptr)
                    if (const Xml* from = found->find("surface/init_from"))
                        at = trimmed(from->text);
                const Xml* image = byId(at);
                const Xml* from = image == nullptr || image->name != "image" ? nullptr : image->child("init_from");
                if (from == nullptr)
                    return {};
                const Xml* inner = from->child("ref");
                return fileOf(trimmed(inner == nullptr ? from->text : inner->text));
            }

            Xml file_;
            std::map<std::string, const Xml*> ids_;
            Transform turn_, toModel_, toFile_;
            std::map<const Xml*, Id> nodes_;
            std::set<const Xml*> busy_;
            std::set<Id> shared_;
            std::map<std::string, Id> shapes_, painted_;
            std::set<std::string> named_;
            std::map<std::pair<const Xml*, Meaning>, std::pair<int, int>> sources_;
        };
    }

    Imported fromCollada(const Bytes& data, bool merge, const std::function<std::optional<Bytes>(const std::string& name)>& beside) { return Reader(merge, beside).read(data); }
}
