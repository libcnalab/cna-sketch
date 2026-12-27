// SPDX-License-Identifier: MIT
#include "core/Export.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <numbers>
#include <set>
#include <tuple>

#include <nlohmann/json.hpp>

#include "core/Colors.hpp"
#include "core/Dxf.hpp"
#include "core/Image.hpp"
#include "core/Openings.hpp"
#include "core/Smooth.hpp"
#include "core/Xml.hpp"

namespace sketch::exports
{
    namespace
    {
        constexpr int DEEPEST = 60;

        struct Corner
        {
            Vec3 at, normal;
            Vec2 texture; ///< in tiles of the texture, upwards
        };
        struct Polygon
        {
            Id material = NONE;
            bool twoSided = true; ///< whether it stands for the other side, too
            std::vector<Corner> corners; ///< counter-clockwise from the side that is meant
            Id layer = 0;
        };

        bool isConvex(const std::vector<Vec3>& loop, Vec3 normal)
        {
            const std::size_t n = loop.size();
            for (std::size_t i = 0; i < n; ++i)
            {
                const Vec3 a = loop[(i + 1) % n] - loop[i], b = loop[(i + 2) % n] - loop[(i + 1) % n];
                if (dot(cross(a, b), normal) < -1e-9 * length(a) * length(b))
                    return false;
            }
            return true;
        }

        /// What a definition itself shows, in its own coordinates.
        /// @param around the material of the instances around it, for faces without their own
        std::vector<Polygon> polygonsOf(const Model& model, const Definition& d, Id around, bool triangles, bool bothSides)
        {
            std::vector<Polygon> all;
            const Mesh& mesh = d.mesh;
            const auto cut = cutFaces(model, d);
            SmoothNormals smooth(mesh);
            for (const Id f : mesh.faces.ids())
            {
                const Face& face = mesh.faces[f];
                if (face.look.hidden || !model.isLayerVisible(face.look.layer))
                    continue;
                // The shape first, as pieces of corners with their normals.
                std::vector<std::vector<std::pair<Vec3, Vec3>>> pieces;
                if (const auto open = cut.find(f); open != cut.end())
                {
                    const auto corners = trianglesOf(open->second, face.plane);
                    for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                        pieces.push_back({{corners[i], face.plane.normal}, {corners[i + 1], face.plane.normal}, {corners[i + 2], face.plane.normal}});
                }
                else if (!triangles && face.holes.empty() && isConvex(mesh.points(face.outer), face.plane.normal))
                {
                    auto& piece = pieces.emplace_back();
                    for (const Id v : face.outer)
                        piece.emplace_back(mesh.position(v), smooth.at(f, v));
                }
                else
                {
                    const auto corners = mesh.triangleVertices(f);
                    for (std::size_t i = 0; i + 2 < corners.size(); i += 3)
                    {
                        auto& piece = pieces.emplace_back();
                        for (std::size_t k = 0; k < 3; ++k)
                            piece.emplace_back(mesh.position(corners[i + k]), smooth.at(f, corners[i + k]));
                    }
                }

                const Id front = face.look.front != NONE ? face.look.front : around, back = face.look.back != NONE ? face.look.back : around;
                const PlaneFrame frame(face.plane);
                const auto write = [&](bool isBack, bool twoSided) {
                    const Id material = isBack ? back : front;
                    const Placement placement = mesh.shownPlacement(face, isBack);
                    const double width = model.materials.has(material) ? model.materials[material].width : 1000, height = model.materials.has(material) ? model.materials[material].height : 1000;
                    for (const auto& piece : pieces)
                    {
                        Polygon& one = all.emplace_back(Polygon{material, twoSided, {}, face.look.layer});
                        for (const auto& [p, n] : piece)
                        {
                            const Vec2 at = placement.at(onPlane(frame, p));
                            one.corners.push_back({p, isBack ? -n : n, {(isBack ? -at.x : at.x) / width, at.y / height}});
                        }
                        if (isBack)
                            std::ranges::reverse(one.corners);
                    }
                };
                // Painted on one side only, a face shows that side.
                if (front == back || back == NONE)
                    write(false, true);
                else if (front == NONE)
                    write(true, true);
                else
                {
                    write(false, !bothSides);
                    if (bothSides)
                        write(true, false);
                }
            }
            return all;
        }

        std::vector<std::pair<Vec3, Vec3>> linesOf(const Model& model, const Mesh& mesh)
        {
            std::vector<std::pair<Vec3, Vec3>> all;
            for (const Id e : mesh.edges.ids())
                if (const Edge& edge = mesh.edges[e]; !edge.hidden && !edge.soft && model.isLayerVisible(edge.layer))
                    all.push_back(mesh.ends(e));
            return all;
        }

        /// A name that every file system and every reader of files takes.
        std::string plain(const std::string& name, const std::string& otherwise)
        {
            std::string result;
            for (const char c : name)
                if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '.' || c == '_')
                    result += c;
                else if (!result.ends_with('_'))
                    result += '_';
            while (result.starts_with('.'))
                result.erase(0, 1);
            return result.empty() || result == "_" ? otherwise : result;
        }
        std::string unused(std::set<std::string>& taken, const std::string& name)
        {
            std::string one = name;
            for (int i = 2; !taken.insert(one).second; ++i)
                one = name + "_" + std::to_string(i);
            return one;
        }

        /// The textures of the materials that are used, as files that every program reads.
        class Textures
        {
        public:
            struct Sheet
            {
                std::string name, type; ///< with its ending; MIME type
                Bytes data;
                enum class See : std::uint8_t { Solid, Holes, Pale } see = See::Solid;
            };
            explicit Textures(const Model& model) : model_(model) {}
            /// The index of the texture of a material, or nothing.
            std::optional<std::size_t> of(Id material)
            {
                if (!model_.materials.has(material))
                    return std::nullopt;
                const Material& one = model_.materials[material];
                const auto source = model_.textures.find(one.texture);
                if (one.texture.empty() || source == model_.textures.end())
                    return std::nullopt;
                const auto key = std::pair{one.texture, one.isTinted() ? material : NONE};
                if (const auto known = known_.find(key); known != known_.end())
                    return known->second;
                auto image = decodeImage(*source->second);
                if (!image)
                    return known_[key] = std::nullopt;
                Sheet sheet;
                std::size_t clear = 0, half = 0;
                for (std::size_t i = 3; i < image->rgba.size(); i += 4)
                    (image->rgba[i] < 26 ? clear : half) += image->rgba[i] < 230 ? 1 : 0;
                const std::size_t all = image->rgba.size() / 4;
                sheet.see = half * 5 > all ? Sheet::See::Pale : clear + half > all / 1000 ? Sheet::See::Holes : Sheet::See::Solid;
                const Bytes& raw = *source->second;
                const bool png = raw.size() > 4 && raw[0] == 0x89 && raw[1] == 'P', jpeg = raw.size() > 3 && raw[0] == 0xff && raw[1] == 0xd8;
                std::string name = plain(one.isTinted() ? one.name : one.texture, "texture");
                if (const auto point = name.rfind('.'); point != std::string::npos && point > 0 && name.size() - point <= 5)
                    name.erase(point);
                if (!one.isTinted() && (png || jpeg))
                    sheet.data = raw;
                else
                {
                    tint(*image, one);
                    sheet.data = encodePng(*image);
                }
                const bool asJpeg = jpeg && !one.isTinted();
                sheet.type = asJpeg ? "image/jpeg" : "image/png";
                sheet.name = unused(taken_, name) + (asJpeg ? ".jpg" : ".png");
                sheets.push_back(std::move(sheet));
                return known_[key] = sheets.size() - 1;
            }
            std::vector<Sheet> sheets;

        private:
            const Model& model_;
            std::map<std::pair<std::string, Id>, std::optional<std::size_t>> known_;
            std::set<std::string> taken_;
        };

        Bytes bytesOf(const std::string& text) { return {text.begin(), text.end()}; }

        std::string number(double value, int digits)
        {
            std::string text = std::format("{:.{}f}", value, digits);
            text.erase(text.find_last_not_of('0') + 1);
            if (text.ends_with('.'))
                text.pop_back();
            return text == "-0" ? "0" : text;
        }

        // ---- OBJ ---------------------------------------------------------------------------------------

        class ObjWriter
        {
        public:
            ObjWriter(const Model& model, const ObjOptions& options) : model_(model), options_(options), textures_(model) {}

            std::vector<File> write(const std::string& name)
            {
                const std::string beside = plain(name, "model");
                visit(Model::ROOT, {}, NONE, model_.title.empty() ? "Model" : model_.title, 0);
                std::string head = "# CNA Sketch\n# one unit is " + number(options_.unit, 3) + " mm\n";
                std::vector<File> files;
                files.push_back({name + ".obj", {}});
                if (!materials_.empty())
                {
                    head += "mtllib " + beside + ".mtl\n";
                    std::string list = "# CNA Sketch\n";
                    for (const auto& [material, called] : materials_)
                    {
                        const Color color = model_.materials.has(material) ? model_.materials[material].color : model_.style.front;
                        const auto sheet = textures_.of(material);
                        const auto part = [&](std::uint8_t v) { return sheet ? std::string("1") : number(v / 255.0, 4); };
                        list += "\nnewmtl " + called + "\nKa 0 0 0\nKd " + part(color.r) + " " + part(color.g) + " " + part(color.b) + "\nKs 0 0 0\nd " + number(color.a / 255.0, 4) + "\nillum 1\n";
                        if (sheet)
                        {
                            const std::string file = beside + "/" + textures_.sheets[*sheet].name;
                            list += "map_Kd " + file + "\n";
                            if (textures_.sheets[*sheet].see != Textures::Sheet::See::Solid)
                                list += "map_d " + file + "\n";
                        }
                    }
                    files.push_back({beside + ".mtl", bytesOf(list)});
                    for (auto& sheet : textures_.sheets)
                        files.push_back({beside + "/" + sheet.name, std::move(sheet.data)});
                }
                files.front().data = bytesOf(head + text_);
                return files;
            }

        private:
            [[nodiscard]] Vec3 turned(Vec3 v) const { return options_.yUp ? Vec3{v.x, v.z, -v.y} : v; }
            int index(std::map<std::string, int>& known, const char* kind, const std::string& value)
            {
                const auto [at, fresh] = known.try_emplace(value, static_cast<int>(known.size()) + 1);
                if (fresh)
                    text_ += std::string(kind) + " " + value + "\n";
                return at->second;
            }
            static std::string three(Vec3 v, int digits) { return number(v.x, digits) + " " + number(v.y, digits) + " " + number(v.z, digits); }
            int place(Vec3 p) { return index(places_, "v", three(turned(p) / options_.unit, 6)); }
            const std::string& nameOf(Id material)
            {
                const auto [at, fresh] = materials_.try_emplace(material);
                if (fresh)
                    at->second = unused(taken_, model_.materials.has(material) ? plain(model_.materials[material].name, "Material") : "Default");
                return at->second;
            }

            void visit(Id definition, const Transform& at, Id around, const std::string& name, int deep)
            {
                const Definition& d = model_.definition(definition);
                auto polygons = polygonsOf(model_, d, around, options_.triangles, options_.bothSides);
                std::ranges::stable_sort(polygons, {}, &Polygon::material);
                const auto lines = options_.edges ? linesOf(model_, d.mesh) : std::vector<std::pair<Vec3, Vec3>>{};
                if (!polygons.empty() || !lines.empty())
                    text_ += "o " + unused(objects_, plain(name, "Group")) + "\n";
                const std::string* used = nullptr;
                for (Polygon& one : polygons)
                {
                    if (at.isMirrored())
                        std::ranges::reverse(one.corners);
                    std::string face = "f";
                    for (const Corner& corner : one.corners)
                    {
                        const int v = place(at.point(corner.at)), vt = index(textured_, "vt", number(corner.texture.x, 6) + " " + number(corner.texture.y, 6)),
                                  vn = index(normals_, "vn", three(turned(at.normal(corner.normal)), 5));
                        face += " " + std::to_string(v) + "/" + std::to_string(vt) + "/" + std::to_string(vn);
                    }
                    if (const std::string& called = nameOf(one.material); used != &called)
                    {
                        used = &called;
                        text_ += "usemtl " + called + "\n";
                    }
                    text_ += face + "\n";
                }
                for (const auto& [a, b] : lines)
                {
                    const int from = place(at.point(a)), to = place(at.point(b));
                    text_ += "l " + std::to_string(from) + " " + std::to_string(to) + "\n";
                }
                if (deep < DEEPEST)
                    for (const Id i : d.instances.ids())
                        if (const Instance& one = d.instances[i]; !one.hidden && model_.isLayerVisible(one.layer))
                            visit(one.definition, at * one.at, one.material != NONE ? one.material : around, one.name.empty() ? model_.definition(one.definition).name : one.name, deep + 1);
            }

            const Model& model_;
            ObjOptions options_;
            Textures textures_;
            std::string text_;
            std::map<std::string, int> places_, textured_, normals_;
            std::map<Id, std::string> materials_;
            std::set<std::string> taken_, objects_;
        };

        // ---- glTF --------------------------------------------------------------------------------------

        using Json = nlohmann::json;

        class GltfWriter
        {
        public:
            GltfWriter(const Model& model, const GltfOptions& options) : model_(model), options_(options), textures_(model) {}

            std::vector<File> write(const std::string& name)
            {
                json_ = {{"asset", {{"version", "2.0"}, {"generator", "CNA Sketch"}}}, {"scene", 0}};
                const int root = visit(Model::ROOT, {}, NONE, model_.title.empty() ? name : model_.title, 0);
                Json scene = {{"name", model_.title.empty() ? name : model_.title}};
                if (root >= 0)
                {
                    // The blue axis is up here, the second one is there.
                    json_["nodes"][static_cast<std::size_t>(root)]["rotation"] = {-std::sqrt(0.5), 0, 0, std::sqrt(0.5)};
                    scene["nodes"] = {root};
                }
                json_["scenes"] = Json::array({scene});

                const std::string beside = plain(name, "model");
                std::vector<File> files;
                files.push_back({name + (options_.binary ? ".glb" : ".gltf"), {}});
                for (auto& sheet : textures_.sheets)
                {
                    Json image = {{"name", sheet.name.substr(0, sheet.name.rfind('.'))}};
                    if (options_.binary)
                    {
                        image["bufferView"] = view(sheet.data.data(), sheet.data.size(), 0);
                        image["mimeType"] = sheet.type;
                    }
                    else
                    {
                        image["uri"] = beside + "/" + sheet.name;
                        files.push_back({beside + "/" + sheet.name, std::move(sheet.data)});
                    }
                    json_["textures"].push_back({{"source", json_.contains("images") ? json_["images"].size() : 0}, {"sampler", 0}});
                    json_["images"].push_back(std::move(image));
                }
                if (!textures_.sheets.empty())
                    json_["samplers"] = Json::array({{{"magFilter", 9729}, {"minFilter", 9987}, {"wrapS", 10497}, {"wrapT", 10497}}});
                while (bin_.size() % 4 != 0)
                    bin_.push_back(0);
                if (!bin_.empty())
                {
                    json_["buffers"] = Json::array({{{"byteLength", bin_.size()}}});
                    if (!options_.binary)
                    {
                        json_["buffers"][0]["uri"] = beside + ".bin";
                        files.insert(files.begin() + 1, {beside + ".bin", bin_});
                    }
                }
                std::string text = json_.dump(options_.binary ? -1 : 1, ' ', false, Json::error_handler_t::replace);
                if (!options_.binary)
                {
                    files.front().data = bytesOf(text + "\n");
                    return files;
                }
                while (text.size() % 4 != 0)
                    text += ' ';
                Bytes& out = files.front().data;
                const auto word = [&](std::size_t value) {
                    for (int i = 0; i < 4; ++i)
                        out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
                };
                word(0x46546C67); // "glTF"
                word(2);
                word(12 + 8 + text.size() + (bin_.empty() ? 0 : 8 + bin_.size()));
                word(text.size());
                word(0x4E4F534A); // "JSON"
                out.insert(out.end(), text.begin(), text.end());
                if (!bin_.empty())
                {
                    word(bin_.size());
                    word(0x004E4942); // "BIN"
                    out.insert(out.end(), bin_.begin(), bin_.end());
                }
                return files;
            }

        private:
            static constexpr double METRE = 1000;

            int view(const void* data, std::size_t size, int target)
            {
                while (bin_.size() % 4 != 0)
                    bin_.push_back(0);
                Json one = {{"buffer", 0}, {"byteOffset", bin_.size()}, {"byteLength", size}};
                if (target != 0)
                    one["target"] = target;
                const auto* from = static_cast<const std::uint8_t*>(data);
                bin_.insert(bin_.end(), from, from + size);
                json_["bufferViews"].push_back(std::move(one));
                return static_cast<int>(json_["bufferViews"].size()) - 1;
            }
            template <typename T>
            int accessor(const std::vector<T>& values, int parts, const char* type, int component, int target, bool range = false)
            {
                Json one = {{"bufferView", view(values.data(), values.size() * sizeof(T), target)}, {"componentType", component}, {"count", values.size() / static_cast<std::size_t>(parts)}, {"type", type}};
                if (range)
                {
                    std::vector<T> low(values.begin(), values.begin() + parts), high = low;
                    for (std::size_t i = 0; i < values.size(); ++i)
                    {
                        T& l = low[i % static_cast<std::size_t>(parts)];
                        T& h = high[i % static_cast<std::size_t>(parts)];
                        l = std::min(l, values[i]);
                        h = std::max(h, values[i]);
                    }
                    one["min"] = low;
                    one["max"] = high;
                }
                json_["accessors"].push_back(std::move(one));
                return static_cast<int>(json_["accessors"].size()) - 1;
            }

            int addMaterial(Json one)
            {
                json_["materials"].push_back(std::move(one));
                return static_cast<int>(json_["materials"].size()) - 1;
            }
            static Json linear(Color c)
            {
                const auto part = [](std::uint8_t v) {
                    const double s = v / 255.0;
                    return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
                };
                return Json::array({part(c.r), part(c.g), part(c.b), c.a / 255.0});
            }
            int material(Id id, bool twoSided)
            {
                const auto [at, fresh] = materials_.try_emplace({id, twoSided}, 0);
                if (!fresh)
                    return at->second;
                const Material one = model_.materials.has(id) ? model_.materials[id] : Material{"Default", model_.style.front, "", 1000, 1000};
                Json surface = {{"metallicFactor", 0}, {"roughnessFactor", 0.9}};
                Json result = {{"name", one.name}, {"doubleSided", twoSided}};
                bool clear = one.color.a < 255;
                if (const auto sheet = textures_.of(id))
                {
                    surface["baseColorTexture"] = {{"index", *sheet}};
                    surface["baseColorFactor"] = {1, 1, 1, one.color.a / 255.0};
                    const auto see = textures_.sheets[*sheet].see;
                    clear = clear || see == Textures::Sheet::See::Pale;
                    if (!clear && see == Textures::Sheet::See::Holes)
                        result["alphaMode"] = "MASK";
                }
                else
                    surface["baseColorFactor"] = linear(one.color);
                if (clear)
                    result["alphaMode"] = "BLEND";
                result["pbrMetallicRoughness"] = std::move(surface);
                return at->second = addMaterial(std::move(result));
            }

            /// The content of a definition as a mesh, or -1 if there is nothing to see. @param bake what a node cannot say
            int mesh(Id definition, Id around, const Transform& bake)
            {
                const auto key = std::tuple{definition, around, std::array{bake.x.x, bake.x.y, bake.x.z, bake.y.x, bake.y.y, bake.y.z, bake.z.x, bake.z.y, bake.z.z, bake.t.x, bake.t.y, bake.t.z}};
                if (const auto known = meshes_.find(key); known != meshes_.end())
                    return known->second;
                const Definition& d = model_.definition(definition);
                std::map<int, std::vector<Polygon>> groups;
                for (Polygon& one : polygonsOf(model_, d, around, true, true))
                    groups[material(one.material, one.twoSided)].push_back(std::move(one));
                Json parts = Json::array();
                for (const auto& [used, polygons] : groups)
                {
                    std::vector<float> places, normals, textures;
                    std::vector<std::uint32_t> indices;
                    std::map<std::array<float, 8>, std::uint32_t> known;
                    for (const Polygon& one : polygons)
                    {
                        std::array<std::uint32_t, 3> three{};
                        for (std::size_t i = 0; i < 3; ++i)
                        {
                            const Vec3 p = bake.point(one.corners[i].at) / METRE, n = bake.normal(one.corners[i].normal);
                            const std::array<float, 8> all{static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z), static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z),
                                                           static_cast<float>(one.corners[i].texture.x), static_cast<float>(-one.corners[i].texture.y)}; // rows of a picture go down
                            const auto [at, fresh] = known.try_emplace(all, static_cast<std::uint32_t>(known.size()));
                            if (fresh)
                            {
                                places.insert(places.end(), all.begin(), all.begin() + 3);
                                normals.insert(normals.end(), all.begin() + 3, all.begin() + 6);
                                textures.insert(textures.end(), all.begin() + 6, all.end());
                            }
                            three[i] = at->second;
                        }
                        if (bake.isMirrored())
                            std::swap(three[1], three[2]);
                        if (three[0] != three[1] && three[1] != three[2] && three[0] != three[2])
                            indices.insert(indices.end(), three.begin(), three.end());
                    }
                    if (indices.empty())
                        continue;
                    Json attributes = {{"POSITION", accessor(places, 3, "VEC3", 5126, 34962, true)}, {"NORMAL", accessor(normals, 3, "VEC3", 5126, 34962)}};
                    if (json_["materials"][static_cast<std::size_t>(used)]["pbrMetallicRoughness"].contains("baseColorTexture"))
                        attributes["TEXCOORD_0"] = accessor(textures, 2, "VEC2", 5126, 34962);
                    parts.push_back({{"attributes", std::move(attributes)}, {"indices", accessor(indices, 1, "SCALAR", 5125, 34963)}, {"material", used}});
                }
                if (options_.edges)
                    if (const auto lines = linesOf(model_, d.mesh); !lines.empty())
                    {
                        std::vector<float> places;
                        for (const auto& [a, b] : lines)
                            for (const Vec3 end : {a, b})
                            {
                                const Vec3 p = bake.point(end) / METRE;
                                places.insert(places.end(), {static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z)});
                            }
                        if (ink_ < 0)
                            ink_ = addMaterial({{"name", "Edges"}, {"pbrMetallicRoughness", {{"baseColorFactor", linear(model_.style.edge)}, {"metallicFactor", 0}, {"roughnessFactor", 1}}}});
                        parts.push_back({{"attributes", {{"POSITION", accessor(places, 3, "VEC3", 5126, 34962, true)}}}, {"mode", 1}, {"material", ink_}});
                    }
                if (parts.empty())
                    return meshes_[key] = -1;
                json_["meshes"].push_back({{"name", d.name.empty() ? "Model" : d.name}, {"primitives", std::move(parts)}});
                return meshes_[key] = static_cast<int>(json_["meshes"].size()) - 1;
            }

            /// Makes a node with everything in it. @return its index, or -1 if there is nothing to see
            /// @param at in the node above
            int visit(Id definition, const Transform& at, Id around, const std::string& name, int deep)
            {
                // A node can turn, move and stretch along its own axes. What is skewed goes into the corners.
                const auto across = [](Vec3 a, Vec3 b) { return std::abs(dot(a, b)) <= 1e-9 * length(a) * length(b); };
                const bool straight = across(at.x, at.y) && across(at.y, at.z) && across(at.z, at.x);
                const Transform bake = straight ? Transform{} : at;
                const Definition& d = model_.definition(definition);
                Json node = {{"name", name}};
                if (const int shape = mesh(definition, around, bake); shape >= 0)
                    node["mesh"] = shape;
                if (straight && !at.isIdentity())
                    node["matrix"] = {at.x.x, at.x.y, at.x.z, 0, at.y.x, at.y.y, at.y.z, 0, at.z.x, at.z.y, at.z.z, 0, at.t.x / METRE, at.t.y / METRE, at.t.z / METRE, 1};
                if (deep < DEEPEST)
                    for (const Id i : d.instances.ids())
                        if (const Instance& one = d.instances[i]; !one.hidden && model_.isLayerVisible(one.layer))
                            if (const int child = visit(one.definition, bake * one.at, one.material != NONE ? one.material : around, one.name.empty() ? model_.definition(one.definition).name : one.name, deep + 1); child >= 0)
                                node["children"].push_back(child);
                if (!node.contains("mesh") && !node.contains("children"))
                    return -1;
                json_["nodes"].push_back(std::move(node));
                return static_cast<int>(json_["nodes"].size()) - 1;
            }

            const Model& model_;
            GltfOptions options_;
            Textures textures_;
            Json json_;
            Bytes bin_;
            int ink_ = -1;
            std::map<std::pair<Id, bool>, int> materials_;
            std::map<std::tuple<Id, Id, std::array<double, 12>>, int> meshes_;
        };

        // ---- COLLADA -----------------------------------------------------------------------------------

        class ColladaWriter
        {
        public:
            ColladaWriter(const Model& model, const ColladaOptions& options) : model_(model), options_(options), textures_(model) {}

            std::vector<File> write(const std::string& name)
            {
                const std::string title = model_.title.empty() ? name : model_.title, beside = plain(name, "model");
                const std::string scene = content(Model::ROOT, NONE, 0);
                std::string images, effects, materials;
                for (const auto& [id, count] : materials_)
                {
                    const bool isInk = id == INK;
                    const Material one = isInk ? Material{"Edges", model_.style.edge, "", 1000, 1000} : model_.materials[id];
                    const auto sheet = textures_.of(id); // edges have none
                    const std::string n = std::to_string(count);
                    std::string paint = "<color>" + part(one.color.r) + " " + part(one.color.g) + " " + part(one.color.b) + " 1</color>", samplers, clear = "<color>1 1 1 1</color>";
                    if (sheet)
                    {
                        const std::string image = "image" + std::to_string(*sheet + 1);
                        samplers = "<newparam sid=\"surface\"><surface type=\"2D\"><init_from>" + image + "</init_from></surface></newparam><newparam sid=\"sampler\"><sampler2D><source>surface</source></sampler2D></newparam>";
                        paint = "<texture texture=\"sampler\" texcoord=\"UV\"/>";
                        if (textures_.sheets[*sheet].see != Textures::Sheet::See::Solid)
                            clear = paint;
                    }
                    // Both sides are seen; there is no word for it that all programs share.
                    effects += "<effect id=\"effect" + n + "\"><profile_COMMON>" + samplers + "<technique sid=\"common\"><" + (isInk ? "constant><emission>" : "lambert><diffuse>") + paint + (isInk ? "</emission>" : "</diffuse>") + "<transparent opaque=\"A_ONE\">" + clear +
                               "</transparent><transparency><float>" + number(one.color.a / 255.0, 4) + "</float></transparency></" + (isInk ? "constant" : "lambert") + "></technique><extra><technique profile=\"GOOGLEEARTH\"><double_sided>1</double_sided></technique></extra></profile_COMMON></effect>\n";
                    materials += "<material id=\"material" + n + "\"" + named(one.name) + "><instance_effect url=\"#effect" + n + "\"/>" + inFull(one.name) + "</material>\n";
                }
                std::vector<File> files;
                files.push_back({name + ".dae", {}});
                for (std::size_t i = 0; i < textures_.sheets.size(); ++i)
                {
                    auto& sheet = textures_.sheets[i];
                    images += "<image id=\"image" + std::to_string(i + 1) + "\"><init_from>" + beside + "/" + sheet.name + "</init_from></image>\n";
                    files.push_back({beside + "/" + sheet.name, std::move(sheet.data)});
                }
                const auto library = [](const std::string& what, const std::string& all) { return all.empty() ? std::string{} : "<library_" + what + ">\n" + all + "</library_" + what + ">\n"; };
                const std::string now = std::format("{:%FT%TZ}", std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
                files.front().data = bytesOf("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<COLLADA xmlns=\"http://www.collada.org/2005/11/COLLADASchema\" version=\"1.4.1\">\n<asset><contributor><authoring_tool>CNA Sketch</authoring_tool></contributor><created>" + now + "</created><modified>" + now +
                                             "</modified><unit meter=\"1\" name=\"meter\"/><up_axis>Z_UP</up_axis></asset>\n" + library("images", images) + library("effects", effects) + library("materials", materials) + library("geometries", geometries_) + library("nodes", nodes_) +
                                             "<library_visual_scenes>\n<visual_scene id=\"scene\"><node id=\"model\"" + named(title) + ">\n" + scene + inFull(title) + "</node></visual_scene>\n</library_visual_scenes>\n<scene><instance_visual_scene url=\"#scene\"/></scene>\n</COLLADA>\n");
                return files;
            }

        private:
            static constexpr double METRE = 1000;
            static constexpr Id INK = NONE - 1; ///< the material of edges

            static std::string part(std::uint8_t v) { return number(v / 255.0, 4); }
            /// Names have to be like those in programs: letters, digits, no blanks.
            static std::string simple(const std::string& name)
            {
                const std::string result = plain(name, "_");
                return (result[0] >= '0' && result[0] <= '9') || result[0] == '-' ? "_" + result : result;
            }
            static std::string named(const std::string& name) { return name.empty() ? "" : " name=\"" + simple(name) + "\""; }
            /// The name as it is, if it cannot be written as one, for whoever knows to read it.
            static std::string inFull(const std::string& name) { return name.empty() || simple(name) == name ? "" : "<extra><technique profile=\"CNA_SKETCH\"><name>" + Xml::escaped(name) + "</name></technique></extra>"; }
            /// 0 for what is not painted: it has no material in the file either.
            int material(Id id) { return !model_.materials.has(id) && id != INK ? 0 : materials_.try_emplace(id, static_cast<int>(materials_.size()) + 1).first->second; }

            /// Numbers every value once, as they come.
            struct Values
            {
                std::map<std::string, int> known;
                std::string text;
                std::string of(const std::string& value)
                {
                    const auto [at, fresh] = known.try_emplace(value, static_cast<int>(known.size()));
                    if (fresh)
                        text += value + " ";
                    return std::to_string(at->second);
                }
            };
            static std::string source(const std::string& id, const Values& values, const std::vector<std::string>& names)
            {
                const std::string count = std::to_string(values.known.size());
                std::string result = "<source id=\"" + id + "\"><float_array id=\"" + id + "-array\" count=\"" + std::to_string(values.known.size() * names.size()) + "\">" + values.text + "</float_array><technique_common><accessor source=\"#" + id + "-array\" count=\"" + count +
                                     "\" stride=\"" + std::to_string(names.size()) + "\">";
                for (const auto& one : names)
                    result += "<param name=\"" + one + "\" type=\"float\"/>";
                return result + "</accessor></technique_common></source>\n";
            }

            /// What a definition itself shows as something to be put into a node, or nothing.
            std::string shape(Id definition, Id around)
            {
                const Definition& d = model_.definition(definition);
                std::map<int, std::vector<Polygon>> groups;
                for (Polygon& one : polygonsOf(model_, d, around, options_.triangles, options_.bothSides))
                    groups[material(one.material)].push_back(std::move(one));
                const auto lines = options_.edges ? linesOf(model_, d.mesh) : std::vector<std::pair<Vec3, Vec3>>{};
                if (groups.empty() && lines.empty())
                    return {};
                const std::string id = "shape" + std::to_string(++shapes_);
                Values places, normals, textures;
                const auto three = [](Vec3 v, int digits) { return number(v.x, digits) + " " + number(v.y, digits) + " " + number(v.z, digits); };
                std::string pieces, bound;
                const auto bind = [&](int used) -> std::string {
                    if (used == 0)
                        return {};
                    const std::string called = "material" + std::to_string(used);
                    bound += "<instance_material symbol=\"" + called + "\" target=\"#" + called + "\"><bind_vertex_input semantic=\"UV\" input_semantic=\"TEXCOORD\" input_set=\"0\"/></instance_material>";
                    return "material=\"" + called + "\"";
                };
                const std::string vertices = "<input semantic=\"VERTEX\" source=\"#" + id + "-vertices\" offset=\"0\"/>";
                for (const auto& [used, polygons] : groups)
                {
                    std::string counts, indices;
                    for (const Polygon& one : polygons)
                    {
                        counts += std::to_string(one.corners.size()) + " ";
                        for (const Corner& corner : one.corners)
                            indices += places.of(three(corner.at / METRE, 7)) + " " + normals.of(three(corner.normal, 5)) + " " + textures.of(number(corner.texture.x, 6) + " " + number(corner.texture.y, 6)) + " ";
                    }
                    pieces += "<polylist count=\"" + std::to_string(polygons.size()) + "\" " + bind(used) + ">" + vertices + "<input semantic=\"NORMAL\" source=\"#" + id + "-normals\" offset=\"1\"/><input semantic=\"TEXCOORD\" source=\"#" + id + "-uv\" offset=\"2\" set=\"0\"/><vcount>" + counts +
                              "</vcount><p>" + indices + "</p></polylist>\n";
                }
                if (!lines.empty())
                {
                    std::string indices;
                    for (const auto& [a, b] : lines)
                        indices += places.of(three(a / METRE, 7)) + " " + places.of(three(b / METRE, 7)) + " ";
                    pieces += "<lines count=\"" + std::to_string(lines.size()) + "\" " + bind(material(INK)) + ">" + vertices + "<p>" + indices + "</p></lines>\n";
                }
                geometries_ += "<geometry id=\"" + id + "\"" + named(d.name.empty() ? "Model" : d.name) + "><mesh>\n" + source(id + "-places", places, {"X", "Y", "Z"});
                if (!groups.empty())
                    geometries_ += source(id + "-normals", normals, {"X", "Y", "Z"}) + source(id + "-uv", textures, {"S", "T"});
                geometries_ += "<vertices id=\"" + id + "-vertices\"><input semantic=\"POSITION\" source=\"#" + id + "-places\"/></vertices>\n" + pieces + "</mesh></geometry>\n";
                if (bound.empty())
                    return "<instance_geometry url=\"#" + id + "\"/>\n";
                return "<instance_geometry url=\"#" + id + "\"><bind_material><technique_common>" + bound + "</technique_common></bind_material></instance_geometry>\n";
            }

            /// What stands in the node of a definition.
            std::string content(Id definition, Id around, int deep)
            {
                const Definition& d = model_.definition(definition);
                std::string all = shape(definition, around);
                if (deep >= DEEPEST)
                    return all;
                for (const Id i : d.instances.ids())
                {
                    const Instance& one = d.instances[i];
                    if (one.hidden || !model_.isLayerVisible(one.layer))
                        continue;
                    const Definition& what = model_.definition(one.definition);
                    const std::string inside = use(one.definition, one.material != NONE ? one.material : around, deep + 1);
                    if (inside.empty())
                        continue;
                    const Transform& t = one.at;
                    std::string matrix;
                    for (const auto& [x, y, z, o] : {std::tuple{t.x.x, t.y.x, t.z.x, t.t.x}, {t.x.y, t.y.y, t.z.y, t.t.y}, {t.x.z, t.y.z, t.z.z, t.t.z}})
                        matrix += number(x, 12) + " " + number(y, 12) + " " + number(z, 12) + " " + number(o / METRE, 9) + " ";
                    // A component has its name in the library.
                    const std::string called = one.name.empty() && what.kind != Definition::Kind::Component ? what.name : one.name;
                    all += "<node" + named(called) + "><matrix>" + matrix + "0 0 0 1</matrix>" + inside + inFull(called) + "</node>\n";
                }
                return all;
            }
            /// A component is in the library, a group where it is used. @return nothing if there is nothing to see
            std::string use(Id definition, Id around, int deep)
            {
                const Definition& d = model_.definition(definition);
                if (d.kind != Definition::Kind::Component)
                    return content(definition, around, deep);
                const auto [at, fresh] = known_.try_emplace({definition, around}, "");
                if (fresh)
                    if (const std::string inside = content(definition, around, deep); !inside.empty())
                    {
                        const std::string id = "component" + std::to_string(++components_);
                        nodes_ += "<node id=\"" + id + "\"" + named(d.name) + ">\n" + inside + inFull(d.name) + "</node>\n";
                        known_[{definition, around}] = "<instance_node url=\"#" + id + "\"/>";
                    }
                return known_[{definition, around}];
            }

            const Model& model_;
            ColladaOptions options_;
            Textures textures_;
            std::map<Id, int> materials_;
            std::map<std::pair<Id, Id>, std::string> known_;
            std::string geometries_, nodes_;
            int shapes_ = 0, components_ = 0;
        };

        // ---- DXF ---------------------------------------------------------------------------------------

        class DxfWriter
        {
        public:
            DxfWriter(const Model& model, const DxfOptions& options) : model_(model), options_(options) {}

            std::vector<File> write(const std::string& name)
            {
                std::string root;
                content(root, Model::ROOT, {}, BY_LAYER, 0);
                std::string text = "999\nCNA Sketch, one unit is " + number(options_.unit, 3) + " mm\n" + group(0, "SECTION") + group(2, "HEADER") + group(9, "$ACADVER") + group(1, "AC1009");
                if (const Box box = model_.bounds(Model::ROOT, true); !box.isEmpty())
                    text += group(9, "$EXTMIN") + point(10, box.low) + group(9, "$EXTMAX") + point(10, box.high);
                text += group(0, "ENDSEC") + group(0, "SECTION") + group(2, "TABLES") + group(0, "TABLE") + group(2, "LTYPE") + group(70, "1") + group(0, "LTYPE") + group(2, "CONTINUOUS") + group(70, "0") + group(3, "Solid line") + group(72, "65") + group(73, "0") + group(40, "0") + group(0, "ENDTAB");
                std::string layers = layer("0", 7);
                std::size_t count = 1;
                for (const auto& [id, called] : layers_)
                    if (called != "0")
                    {
                        layers += layer(called, dxf::nearestTo(model_.layers[id].color));
                        ++count;
                    }
                text += group(0, "TABLE") + group(2, "LAYER") + group(70, std::to_string(count)) + layers + group(0, "ENDTAB") + group(0, "ENDSEC");
                text += group(0, "SECTION") + group(2, "BLOCKS") + blocks_ + group(0, "ENDSEC") + group(0, "SECTION") + group(2, "ENTITIES") + root + group(0, "ENDSEC") + group(0, "EOF");
                std::vector<File> files;
                files.push_back({name + ".dxf", bytesOf(text)});
                return files;
            }

        private:
            static constexpr int BY_BLOCK = 0, BY_LAYER = 256;

            static std::string group(int code, const std::string& value) { return std::to_string(code) + "\n" + value + "\n"; }
            static std::string plainPoint(int code, Vec3 p) { return group(code, number(p.x, 6)) + group(code + 10, number(p.y, 6)) + group(code + 20, number(p.z, 6)); }
            [[nodiscard]] std::string point(int code, Vec3 p) const { return plainPoint(code, p / options_.unit); }
            static std::string layer(const std::string& name, int color) { return group(0, "LAYER") + group(2, name) + group(70, "0") + group(62, std::to_string(color)) + group(6, "CONTINUOUS"); }

            /// Old programs take letters, digits and three signs, thirty-one at most.
            static std::string called(std::set<std::string>& taken, const std::string& name, const std::string& otherwise)
            {
                std::string one = plain(name, otherwise).substr(0, 26);
                std::ranges::replace(one, '.', '_');
                // Upper and lower case are the same there.
                std::string same = one;
                std::ranges::transform(same, same.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                const std::string free = unused(taken, same);
                return one + free.substr(same.size());
            }
            const std::string& layerOf(Id layer)
            {
                const auto [at, fresh] = layers_.try_emplace(layer, "0");
                if (fresh && layer != 0 && model_.layers.has(layer))
                    at->second = called(layerNames_, model_.layers[layer].name, "Layer");
                return at->second;
            }
            std::string begin(const char* kind, Id layer, int color)
            {
                std::string text = group(0, kind) + group(8, layerOf(layer));
                return color == BY_LAYER ? text : text + group(62, std::to_string(color));
            }
            [[nodiscard]] int colorOf(Id material, int around) const { return model_.materials.has(material) ? dxf::nearestTo(model_.materials[material].color) : around; }

            /// @param around what faces without a material get
            void content(std::string& to, Id definition, const Transform& at, int around, int deep)
            {
                const Definition& d = model_.definition(definition);
                if (options_.faces)
                {
                    using Ends = std::array<double, 6>;
                    const auto between = [](Vec3 a, Vec3 b) {
                        const std::array<double, 3> p{a.x, a.y, a.z}, q{b.x, b.y, b.z};
                        const auto& [low, high] = std::minmax(p, q);
                        return Ends{low[0], low[1], low[2], high[0], high[1], high[2]};
                    };
                    std::set<Ends> seen;
                    if (!options_.edges)
                        for (const auto& [a, b] : linesOf(model_, d.mesh))
                            seen.insert(between(a, b));
                    for (const Polygon& one : polygonsOf(model_, d, NONE, false, false))
                    {
                        const std::string head = begin("3DFACE", one.layer, colorOf(one.material, around));
                        const std::size_t n = one.corners.size();
                        const auto piece = [&](std::array<std::size_t, 4> of) {
                            if (at.isMirrored())
                                of = {of[0], of[3], of[2], of[1]};
                            if (of[2] != of[3] && of[1] == of[2])
                                of = {of[0], of[1], of[3], of[3]};
                            int hidden = 0;
                            std::string places;
                            for (int i = 0; i < 4; ++i)
                            {
                                const Vec3 p = one.corners[of[static_cast<std::size_t>(i)]].at, q = one.corners[of[static_cast<std::size_t>((i + 1) % 4)]].at;
                                places += point(10 + i, at.point(p));
                                hidden |= seen.contains(between(p, q)) ? 0 : 1 << i;
                            }
                            to += head + places + (hidden == 0 ? "" : group(70, std::to_string(hidden)));
                        };
                        if (n == 4)
                            piece({0, 1, 2, 3});
                        else
                            for (std::size_t i = 1; i + 1 < n; ++i)
                                piece({0, i, i + 1, i + 1});
                    }
                }
                if (options_.edges)
                    for (const Id e : d.mesh.edges.ids())
                        if (const Edge& edge = d.mesh.edges[e]; !edge.hidden && !edge.soft && model_.isLayerVisible(edge.layer))
                        {
                            const auto [a, b] = d.mesh.ends(e);
                            to += begin("LINE", edge.layer, BY_LAYER) + point(10, at.point(a)) + point(11, at.point(b));
                        }
                if (deep >= DEEPEST)
                    return;
                for (const Id i : d.instances.ids())
                {
                    const Instance& one = d.instances[i];
                    if (one.hidden || !model_.isLayerVisible(one.layer))
                        continue;
                    const Transform there = at * one.at;
                    const int color = colorOf(one.material, around);
                    const double x = length(there.x), y = length(there.y), z = length(there.z);
                    if (std::abs(dot(there.x, there.y)) > 1e-7 * x * y || std::abs(dot(there.y, there.z)) > 1e-7 * y * z || std::abs(dot(there.x, there.z)) > 1e-7 * x * z)
                    {
                        content(to, one.definition, there, color, deep + 1); // a block can be turned and scaled, but not skewed
                        continue;
                    }
                    const std::string& block = blockOf(one.definition, deep);
                    if (block.empty())
                        continue;
                    const Transform frame = dxf::frameOf(there.z);
                    const Vec3 along = there.x / x;
                    to += begin("INSERT", one.layer, color) + group(2, block) + point(10, Vec3{dot(there.t, frame.x), dot(there.t, frame.y), dot(there.t, frame.z)});
                    to += group(41, number(x, 9)) + group(42, number(there.isMirrored() ? -y : y, 9)) + group(43, number(z, 9)) + group(50, number(std::atan2(dot(along, frame.y), dot(along, frame.x)) * 180 / std::numbers::pi, 9));
                    if (frame.z.z < 1 - 1e-12)
                        to += group(210, number(frame.z.x, 12)) + group(220, number(frame.z.y, 12)) + group(230, number(frame.z.z, 12));
                }
            }

            /// The name of the block with the content of a definition, or nothing if it is empty.
            const std::string& blockOf(Id definition, int deep)
            {
                const auto [at, fresh] = names_.try_emplace(definition);
                if (!fresh)
                    return at->second;
                std::string inside;
                content(inside, definition, {}, BY_BLOCK, deep + 1);
                if (inside.empty())
                    return names_[definition];
                const Definition& d = model_.definition(definition);
                // Those with a star have no name for the user.
                const std::string name = d.kind == Definition::Kind::Component ? called(blockNames_, d.name, "Component") : "*U" + std::to_string(++groups_);
                blocks_ += group(0, "BLOCK") + group(8, "0") + group(2, name) + group(70, name.starts_with('*') ? "1" : "0") + plainPoint(10, {}) + group(3, name) + inside + group(0, "ENDBLK") + group(8, "0");
                return names_[definition] = name;
            }

            const Model& model_;
            DxfOptions options_;
            std::string blocks_;
            std::map<Id, std::string> layers_, names_;
            std::set<std::string> layerNames_{"0"}, blockNames_;
            int groups_ = 0;
        };

        // ---- a list ------------------------------------------------------------------------------------

        class ReportWriter
        {
        public:
            explicit ReportWriter(const Model& model) : model_(model) {}

            std::vector<File> write(const std::string& name)
            {
                (void)visit(Model::ROOT, {}, NONE, 0);
                std::string text = "\xef\xbb\xbfKind,Name,Layer,Material,Quantity,Width (mm),Depth (mm),Height (mm),Area (m2),Volume (m3)\r\n";
                for (const auto& [row, count] : rows_)
                    text += line({row.component ? "Component" : "Group", row.name, row.layer, row.material, std::to_string(count), row.size[0], row.size[1], row.size[2], row.area, row.volume});
                std::map<std::string, double> painted;
                for (const auto& [material, area] : areas_)
                    painted[nameOf(material)] += area;
                for (const auto& [material, area] : painted)
                    text += line({"Material", material, "", "", "", "", "", "", number(area / 1e6, 4), ""});
                std::vector<File> files;
                files.push_back({name + ".csv", bytesOf(text)});
                return files;
            }

        private:
            struct Row
            {
                bool component = false;
                std::string name, layer, material;
                std::array<std::string, 3> size;
                std::string area, volume;
                auto operator<=>(const Row&) const = default;
            };
            /// Quoted where it needs to be. What begins like a formula would be reckoned by a spreadsheet.
            static std::string cell(const std::string& text)
            {
                std::string plain = !text.empty() && std::string_view("=+-@").contains(text.front()) && text.find_first_not_of("+-.0123456789") != std::string::npos ? "'" + text : text;
                if (plain.find_first_of(",\"\r\n") == std::string::npos)
                    return plain;
                std::string quoted = "\"";
                for (const char c : plain)
                    quoted += c == '"' ? std::string("\"\"") : std::string(1, c);
                return quoted + "\"";
            }
            static std::string line(const std::vector<std::string>& cells)
            {
                std::string text;
                for (const std::string& one : cells)
                    text += (&one == &cells.front() ? "" : ",") + cell(one);
                return text + "\r\n";
            }
            [[nodiscard]] std::string nameOf(Id material) const { return model_.materials.has(material) ? model_.materials[material].name : "Default"; }

            /// @return the area of the faces in it
            double visit(Id definition, const Transform& at, Id around, int deep)
            {
                const Definition& d = model_.definition(definition);
                double area = 0;
                for (const Polygon& one : polygonsOf(model_, d, around, false, false))
                {
                    Vec3 twice;
                    const Vec3 first = at.point(one.corners[0].at);
                    for (std::size_t i = 1; i + 1 < one.corners.size(); ++i)
                        twice += cross(at.point(one.corners[i].at) - first, at.point(one.corners[i + 1].at) - first);
                    areas_[one.material] += length(twice) / 2;
                    area += length(twice) / 2;
                }
                if (deep >= DEEPEST)
                    return area;
                for (const Id i : d.instances.ids())
                {
                    const Instance& one = d.instances[i];
                    if (one.hidden || !model_.isLayerVisible(one.layer))
                        continue;
                    const Transform there = at * one.at;
                    const double within = visit(one.definition, there, one.material != NONE ? one.material : around, deep + 1);
                    area += within;
                    const Definition& what = model_.definition(one.definition);
                    Row row;
                    row.component = what.kind == Definition::Kind::Component;
                    row.name = row.component || one.name.empty() ? what.name : one.name;
                    row.layer = model_.layers.has(one.layer) ? model_.layers[one.layer].name : "";
                    row.material = model_.materials.has(one.material) ? nameOf(one.material) : "";
                    if (const Box box = model_.bounds(one.definition, true); !box.isEmpty())
                        row.size = {number((box.high.x - box.low.x) * length(there.x), 1), number((box.high.y - box.low.y) * length(there.y), 1), number((box.high.z - box.low.z) * length(there.z), 1)};
                    row.area = number(within / 1e6, 4);
                    if (what.instances.empty() && what.mesh.isSolid())
                        row.volume = number(what.mesh.volume() * std::abs(there.determinant()) / 1e9, 6);
                    ++rows_[row];
                }
                return area;
            }

            const Model& model_;
            std::map<Row, int> rows_;
            std::map<Id, double> areas_;
        };
    }

    std::vector<File> toReport(const Model& model, const std::string& name) { return ReportWriter(model).write(name); }
    std::vector<File> toDxf(const Model& model, const std::string& name, const DxfOptions& options) { return DxfWriter(model, options).write(name); }
    std::vector<File> toObj(const Model& model, const std::string& name, const ObjOptions& options) { return ObjWriter(model, options).write(name); }
    std::vector<File> toCollada(const Model& model, const std::string& name, const ColladaOptions& options) { return ColladaWriter(model, options).write(name); }
    std::vector<File> toGltf(const Model& model, const std::string& name, const GltfOptions& options) { return GltfWriter(model, options).write(name); }
}
