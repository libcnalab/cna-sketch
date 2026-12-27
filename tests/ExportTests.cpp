// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <cstring>
#include <nlohmann/json.hpp>
#include <sstream>

#include "Hand.hpp"
#include "core/Pdf.hpp"
#include "core/Colors.hpp"
#include "core/Commands.hpp"
#include "core/Edit.hpp"
#include "core/Export.hpp"
#include "core/Library.hpp"
#include "core/Openings.hpp"

using namespace sketch;
using json = nlohmann::json;

namespace
{
    struct Obj
    {
        std::vector<Vec3> v, vn;
        std::vector<Vec2> vt;
        struct Corner
        {
            int v, vt, vn;
        };
        struct Face
        {
            std::string material, object;
            std::vector<Corner> corners;
        };
        std::vector<Face> faces;
        int lines = 0;
        std::string library;

        explicit Obj(const Bytes& data)
        {
            std::istringstream in(std::string(data.begin(), data.end()));
            std::string line, material, object;
            while (std::getline(in, line))
            {
                std::istringstream words(line);
                std::string kind;
                words >> kind;
                if (kind == "v" || kind == "vn")
                {
                    Vec3 p;
                    words >> p.x >> p.y >> p.z;
                    (kind == "v" ? v : vn).push_back(p);
                }
                else if (kind == "vt")
                {
                    Vec2 p;
                    words >> p.x >> p.y;
                    vt.push_back(p);
                }
                else if (kind == "usemtl")
                    words >> material;
                else if (kind == "o")
                    words >> object;
                else if (kind == "mtllib")
                    words >> library;
                else if (kind == "l")
                    ++lines;
                else if (kind == "f")
                {
                    Face face{material, object, {}};
                    Corner c{};
                    char slash = 0;
                    while (words >> c.v >> slash >> c.vt >> slash >> c.vn)
                    {
                        EXPECT_TRUE(c.v >= 1 && c.v <= static_cast<int>(v.size()));
                        EXPECT_TRUE(c.vt >= 1 && c.vt <= static_cast<int>(vt.size()));
                        EXPECT_TRUE(c.vn >= 1 && c.vn <= static_cast<int>(vn.size()));
                        face.corners.push_back(c);
                    }
                    EXPECT_GE(face.corners.size(), 3U);
                    faces.push_back(std::move(face));
                }
            }
        }
        std::vector<Vec3> loop(const Face& face) const
        {
            std::vector<Vec3> all;
            for (const Corner& c : face.corners)
                all.push_back(v[static_cast<std::size_t>(c.v - 1)]);
            return all;
        }
        double area(const std::string& material = {}) const
        {
            double sum = 0;
            for (const Face& face : faces)
                if (material.empty() || face.material == material)
                    sum += length(loopNormal(loop(face))) / 2;
            return sum;
        }
        /// Of a closed body whose faces look outwards.
        double volume() const
        {
            double sum = 0;
            for (const Face& face : faces)
            {
                const auto p = loop(face);
                for (std::size_t i = 1; i + 1 < p.size(); ++i)
                    sum += dot(p[0], cross(p[i], p[i + 1])) / 6;
            }
            return sum;
        }
        void expectNormals() const
        {
            for (const Face& face : faces)
                EXPECT_GT(dot(normalized(loopNormal(loop(face))), vn[static_cast<std::size_t>(face.corners[0].vn - 1)]), -0.5);
        }
    };

    struct Gltf
    {
        json j;
        Bytes bin;
        double area = 0, volume = 0;
        Box box;
        int triangles = 0;

        explicit Gltf(const Bytes& data)
        {
            const auto word = [&](std::size_t at) {
                std::uint32_t value = 0;
                std::memcpy(&value, &data[at], 4);
                return value;
            };
            EXPECT_EQ(word(0), 0x46546C67U);
            EXPECT_EQ(word(4), 2U);
            EXPECT_EQ(word(8), data.size());
            const std::size_t text = word(12);
            EXPECT_EQ(text % 4, 0U);
            j = json::parse(data.begin() + 20, data.begin() + 20 + static_cast<std::ptrdiff_t>(text));
            if (20 + text < data.size())
            {
                EXPECT_EQ(word(20 + text), data.size() - 28 - text);
                bin.assign(data.begin() + 28 + static_cast<std::ptrdiff_t>(text), data.end());
                EXPECT_EQ(j["buffers"][0]["byteLength"], bin.size());
            }
            for (const auto& root : j["scenes"][0].value("nodes", json::array()))
                visit(root, {});
        }
        template <typename T>
        std::vector<T> read(std::size_t accessor, std::size_t parts) const
        {
            const auto& a = j["accessors"][accessor];
            const auto& view = j["bufferViews"][a["bufferView"].get<std::size_t>()];
            std::vector<T> all(a["count"].get<std::size_t>() * parts);
            EXPECT_EQ(view["byteLength"].get<std::size_t>(), all.size() * sizeof(T));
            EXPECT_LE(view["byteOffset"].get<std::size_t>() + all.size() * sizeof(T), bin.size());
            std::memcpy(all.data(), &bin[view["byteOffset"].get<std::size_t>()], all.size() * sizeof(T));
            return all;
        }
        void visit(std::size_t index, const Transform& above)
        {
            const json& node = j["nodes"][index];
            Transform at = above;
            if (node.contains("matrix"))
            {
                const auto m = node["matrix"].get<std::vector<double>>();
                at = above * Transform{{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}, {m[12], m[13], m[14]}};
            }
            if (node.contains("rotation"))
            {
                const auto q = node["rotation"].get<std::vector<double>>();
                at = above * Transform::rotation({}, normalized({q[0], q[1], q[2]}), 2 * std::atan2(length(Vec3{q[0], q[1], q[2]}), q[3]));
            }
            if (node.contains("mesh"))
                for (const auto& part : j["meshes"][node["mesh"].get<std::size_t>()]["primitives"])
                {
                    if (part.value("mode", 4) != 4)
                        continue;
                    const auto p = read<float>(part["attributes"]["POSITION"], 3), n = read<float>(part["attributes"]["NORMAL"], 3);
                    const auto indices = read<std::uint32_t>(part["indices"], 1);
                    const auto at3 = [](const std::vector<float>& from, std::size_t i) { return Vec3{from[i * 3], from[i * 3 + 1], from[i * 3 + 2]}; };
                    for (std::size_t i = 0; i < indices.size(); i += 3)
                    {
                        Vec3 a = at3(p, indices[i]), b = at3(p, indices[i + 1]), c = at3(p, indices[i + 2]);
                        EXPECT_GT(dot(normalized(cross(b - a, c - a)), at3(n, indices[i])), -0.5); // a fold that is smoothed bends it
                        a = at.point(a), b = at.point(b), c = at.point(c);
                        for (const Vec3 q : {a, b, c})
                            box.add(q);
                        area += length(cross(b - a, c - a)) / 2;
                        volume += dot(a, cross(b, c)) / 6 * (at.isMirrored() ? -1 : 1);
                        ++triangles;
                    }
                }
            for (const auto& child : node.value("children", json::array()))
                visit(child, at);
        }
    };
    Id paintAll(Document& document, Material material, const Bytes& picture = {})
    {
        Selection all;
        for (const Id f : document.activeContent().mesh.faces.ids())
            all.insert({Entity::Kind::Face, f});
        return commands::paint(document, all, commands::NewMaterial{std::move(material), picture});
    }
}

TEST(Export, ABoxAsObj)
{
    Hand hand;
    hand.box(4000, 3000, 2000);
    const auto files = exports::toObj(hand.editor.document.model(), "My house");
    ASSERT_EQ(files.size(), 2U);
    EXPECT_EQ(files[0].name, "My house.obj");
    EXPECT_EQ(files[1].name, "My_house.mtl");
    const Obj obj(files[0].data);
    EXPECT_EQ(obj.library, "My_house.mtl");
    EXPECT_EQ(obj.v.size(), 8U);
    ASSERT_EQ(obj.faces.size(), 6U); // four corners each
    EXPECT_EQ(obj.lines, 0);
    EXPECT_NEAR(obj.volume(), 4 * 3 * 2, 1e-6);
    obj.expectNormals();
    Box box;
    for (const Vec3 p : obj.v)
        box.add(p);
    EXPECT_LT(distance(box.low, {0, 0, -3}), 1e-9); // y is up
    EXPECT_LT(distance(box.high, {4, 2, 0}), 1e-9);

    exports::ObjOptions options;
    options.unit = 1;
    options.yUp = false;
    options.triangles = options.edges = true;
    const Obj other(exports::toObj(hand.editor.document.model(), "x", options)[0].data);
    EXPECT_EQ(other.faces.size(), 12U);
    EXPECT_EQ(other.lines, 12);
    EXPECT_NEAR(other.volume(), 4000.0 * 3000 * 2000, 1);
}

TEST(Export, ABoxAsGltf)
{
    Hand hand;
    hand.box(4000, 3000, 2000);
    const auto files = exports::toGltf(hand.editor.document.model(), "House");
    ASSERT_EQ(files.size(), 1U);
    EXPECT_EQ(files[0].name, "House.glb");
    const Gltf gltf(files[0].data);
    EXPECT_EQ(gltf.triangles, 12);
    EXPECT_NEAR(gltf.volume, 24, 1e-5);
    EXPECT_LT(distance(gltf.box.low, {0, 0, -3}), 1e-6);
    EXPECT_LT(distance(gltf.box.high, {4, 2, 0}), 1e-6);
    // The same as text with its parts beside it.
    const auto parts = exports::toGltf(hand.editor.document.model(), "House", {true, false});
    ASSERT_EQ(parts.size(), 2U);
    EXPECT_EQ(parts[0].name, "House.gltf");
    const json j = json::parse(parts[0].data);
    EXPECT_EQ(j["buffers"][0]["uri"], "House.bin");
    EXPECT_EQ(j["buffers"][0]["byteLength"], parts[1].data.size());
    EXPECT_EQ(j["meshes"][0]["primitives"].size(), 2U); // with the edges
}

TEST(Export, NothingIsAFile)
{
    const Model empty;
    EXPECT_EQ(exports::toObj(empty, "x").size(), 1U);
    const Gltf gltf(exports::toGltf(empty, "x")[0].data);
    EXPECT_EQ(gltf.triangles, 0);
    EXPECT_FALSE(gltf.j.contains("buffers"));
}

TEST(Export, HolesOpeningsAndWhatIsHidden)
{
    Hand hand;
    hand.editor.document.begin("Draw");
    Mesh& mesh = hand.editor.document.mesh();
    mesh.addPath({{0, 0, 0}, {4000, 0, 0}, {4000, 0, 3000}, {0, 0, 3000}}, true);
    mesh.addPath({{500, 0, 500}, {1500, 0, 500}, {1500, 0, 1500}, {500, 0, 1500}}, true);
    for (const Id f : mesh.faces.ids().list())
        if (mesh.area(f) < 2e6)
            mesh.faces[f].look.hidden = true;
    hand.editor.document.commit();
    EXPECT_NEAR(Obj(exports::toObj(hand.editor.document.model(), "x")[0].data).area(), 11, 1e-6);
    const auto& entry = *std::ranges::find(library::components(), "Window", &library::ComponentEntry::name);
    hand.editor.document.begin("Place");
    commands::Clip clip = commands::clipOf(entry.build(), entry.name);
    const auto put = commands::insert(hand.editor.document, clip, Transform::translation({2500, 0, 1000}));
    hand.editor.document.active().instances[put.begin()->id].glued = true;
    hand.editor.document.commit();
    const Obj obj(exports::toObj(hand.editor.document.model(), "x")[0].data);
    double wall = 0;
    for (const auto& face : obj.faces)
        if (face.object == "Model")
            wall += length(loopNormal(obj.loop(face))) / 2;
    EXPECT_NEAR(wall, 11 - 0.8, 1e-6);
    const Gltf gltf(exports::toGltf(hand.editor.document.model(), "x")[0].data);
    EXPECT_NEAR(gltf.area, obj.area(), 1e-4);
    // Hidden, it is not written; that it opens the wall stays.
    hand.editor.document.select(put);
    commands::setHidden(hand.editor.document, true);
    EXPECT_NEAR(Obj(exports::toObj(hand.editor.document.model(), "x")[0].data).area(), 11 - 0.8, 1e-6);
}

TEST(Export, MaterialsAndTextures)
{
    Hand hand;
    hand.box(2000, 2000, 2000);
    Image picture{4, 2, {}};
    for (int i = 0; i < 8; ++i)
        picture.rgba.insert(picture.rgba.end(), {200, 100, 50, 255});
    Material bricks{"Žluté cihly", {200, 100, 50, 255}, "bricks 1.png", 1000, 500};
    const Id id = paintAll(hand.editor.document, bricks, encodePng(picture));
    auto files = exports::toObj(hand.editor.document.model(), "x");
    ASSERT_EQ(files.size(), 3U);
    EXPECT_EQ(files[2].name.substr(0, 2), "x/");
    EXPECT_TRUE(decodeImage(files[2].data));
    const std::string list(files[1].data.begin(), files[1].data.end());
    EXPECT_NE(list.find("map_Kd " + files[2].name), std::string::npos);
    const Obj obj(files[0].data);
    // Every face is as many tiles wide and high as it should be.
    for (const auto& face : obj.faces)
    {
        Vec2 low{1e9, 1e9}, high{-1e9, -1e9};
        for (const auto& c : face.corners)
        {
            const Vec2 t = obj.vt[static_cast<std::size_t>(c.vt - 1)];
            low = {std::min(low.x, t.x), std::min(low.y, t.y)};
            high = {std::max(high.x, t.x), std::max(high.y, t.y)};
        }
        EXPECT_NEAR(high.x - low.x, 2, 1e-5);
        EXPECT_NEAR(high.y - low.y, 4, 1e-5);
    }
    // In another colour the picture is written as it is shown.
    Material blue = hand.editor.document.model().materials[id];
    commands::recolor(blue, {40, 60, 200, 255});
    blue.color.a = 128;
    commands::changeMaterial(hand.editor.document, id, blue);
    const Gltf gltf(exports::toGltf(hand.editor.document.model(), "x")[0].data);
    ASSERT_EQ(gltf.j["images"].size(), 1U);
    const auto& view = gltf.j["bufferViews"][gltf.j["images"][0]["bufferView"].get<std::size_t>()];
    const auto from = gltf.bin.begin() + view["byteOffset"].get<std::ptrdiff_t>();
    const auto shown = decodeImage(Bytes(from, from + view["byteLength"].get<std::ptrdiff_t>()));
    ASSERT_TRUE(shown);
    EXPECT_GT(shown->mean().b, shown->mean().r);
    EXPECT_EQ(gltf.j["materials"][0]["alphaMode"], "BLEND");
    EXPECT_NEAR(gltf.j["materials"][0]["pbrMetallicRoughness"]["baseColorFactor"][3].get<double>(), 128 / 255.0, 1e-6);
}

TEST(Export, TwoSides)
{
    Hand hand;
    hand.editor.document.begin("Draw");
    hand.editor.document.mesh().addPath({{0, 0, 0}, {1000, 0, 0}, {1000, 0, 1000}, {0, 0, 1000}}, true);
    hand.editor.document.commit();
    const Id f = *hand.mesh().faces.ids().begin();
    (void)commands::paint(hand.editor.document, {{Entity::Kind::Face, f}}, commands::NewMaterial{{"Red", {255, 0, 0, 255}, ""}, {}}, true);
    // Only the back is painted: that one is written.
    const Obj back(exports::toObj(hand.editor.document.model(), "x")[0].data);
    ASSERT_EQ(back.faces.size(), 1U);
    EXPECT_EQ(back.faces[0].material, "Red");
    const Vec3 normal = hand.mesh().faces[f].plane.normal;
    EXPECT_LT(distance(back.vn[0], -Vec3{normal.x, normal.z, -normal.y}), 1e-6);
    (void)commands::paint(hand.editor.document, {{Entity::Kind::Face, f}}, commands::NewMaterial{{"Blue", {0, 0, 255, 255}, ""}, {}}, false);
    EXPECT_EQ(Obj(exports::toObj(hand.editor.document.model(), "x")[0].data).faces.size(), 1U);
    exports::ObjOptions both;
    both.bothSides = true;
    EXPECT_EQ(Obj(exports::toObj(hand.editor.document.model(), "x", both)[0].data).faces.size(), 2U);
    const Gltf gltf(exports::toGltf(hand.editor.document.model(), "x")[0].data);
    ASSERT_EQ(gltf.j["materials"].size(), 2U);
    EXPECT_FALSE(gltf.j["materials"][0]["doubleSided"].get<bool>());
    EXPECT_NEAR(gltf.area, 2, 1e-6);
}

TEST(Export, InstancesMirroredTurnedAndSkewed)
{
    Hand hand;
    hand.box(1000, 2000, 3000);
    hand.editor.selectAll();
    const Id one = commands::makeInstance(hand.editor.document, Definition::Kind::Component, "Block");
    hand.editor.document.begin("Copy");
    const Id definition = hand.editor.document.activeContent().instances[one].definition;
    const Transform turned = Transform::translation({5000, 0, 0}) * Transform::rotation({}, Z_AXIS, 0.7);
    const Transform mirrored = Transform::translation({-4000, 500, 0}) * Transform::scaling({}, {-1, 1, 1});
    const Transform skewed = Transform::translation({0, 6000, 0}) * Transform::scaling({}, {3, 1, 1}) * Transform::rotation({}, Z_AXIS, 0.6);
    for (const Transform& at : {turned, mirrored, skewed})
    {
        Instance copy;
        copy.definition = definition;
        copy.at = at;
        hand.editor.document.active().instances.add(copy);
    }
    hand.editor.document.commit();
    const Obj obj(exports::toObj(hand.editor.document.model(), "x")[0].data);
    EXPECT_NEAR(obj.volume(), 6 + 6 + 6 + 18, 1e-3);
    obj.expectNormals();
    const Gltf gltf(exports::toGltf(hand.editor.document.model(), "x")[0].data);
    EXPECT_NEAR(gltf.volume, 36, 1e-3);
    EXPECT_EQ(gltf.j["meshes"].size(), 2U); // the skewed one has corners of its own
    Box box;
    for (const Vec3 p : obj.v)
        box.add(p);
    EXPECT_LT(distance(box.low, gltf.box.low), 1e-5);
    EXPECT_LT(distance(box.high, gltf.box.high), 1e-5);
}

TEST(Export, TheWholeLibrary)
{
    for (const auto& entry : library::components())
    {
        SCOPED_TRACE(entry.name);
        const Model model = entry.build();
        const auto files = exports::toObj(model, "x");
        const Obj obj(files[0].data);
        obj.expectNormals();
        const Gltf gltf(exports::toGltf(model, "x")[0].data);
        EXPECT_GT(gltf.triangles, 0) << entry.name;
        Box box;
        for (const Vec3 p : obj.v)
            box.add(p);
        EXPECT_LT(distance(box.low, gltf.box.low), 1e-3) << entry.name;
        EXPECT_LT(distance(box.high, gltf.box.high), 1e-3) << entry.name;
    }
}

TEST(Pdf, KeepsAScaleOnThePage)
{
    // A4 lying, 10 mm around: 277 x 190 mm for the picture.
    const pdf::Sheet scaled = pdf::layOut(210, 297, true, 10, 1.5, 50);
    EXPECT_DOUBLE_EQ(scaled.pageWidth, 297);
    EXPECT_DOUBLE_EQ(scaled.width, 277);
    ASSERT_TRUE(scaled.shownHeight);
    EXPECT_DOUBLE_EQ(*scaled.shownHeight, 190 * 50);
    EXPECT_NEAR(static_cast<double>(scaled.pixelsWide) / scaled.pixelsHigh, 277.0 / 190, 1e-3);
    // Without a scale the whole view is on it, in the middle.
    const pdf::Sheet fitting = pdf::layOut(210, 297, false, 10, 2, std::nullopt);
    EXPECT_DOUBLE_EQ(fitting.width, 190);
    EXPECT_DOUBLE_EQ(fitting.height, 95);
    EXPECT_DOUBLE_EQ(fitting.y, 101);
    EXPECT_FALSE(fitting.shownHeight);
    EXPECT_THROW((void)pdf::layOut(15, 15, false, 10, 1, std::nullopt), std::runtime_error);
}

TEST(Pdf, HasAPageAndAPicture)
{
    const Image image{2, 1, {255, 0, 0, 255, 0, 0, 0, 0}};
    const Bytes file = pdf::write(pdf::layOut(210, 297, false, 10, 2, std::nullopt), image, "D\u016fm");
    const std::string text(file.begin(), file.end());
    EXPECT_TRUE(text.starts_with("%PDF-1.4\n"));
    EXPECT_NE(text.find("/MediaBox [0 0 595.276 841.890]"), std::string::npos);
    EXPECT_NE(text.find("/Title <FEFF0044016F006D>"), std::string::npos);
    // The table of the objects has to be right, or no reader opens it.
    for (int i = 1; i <= 6; ++i)
    {
        const auto line = text.find("0000000000 65535 f \n") + static_cast<std::size_t>(20 * i);
        const auto at = static_cast<std::size_t>(std::stoul(text.substr(line, 10)));
        EXPECT_EQ(text.substr(at, 7), std::to_string(i) + " 0 obj");
    }
    EXPECT_THROW((void)pdf::write({}, {}, ""), std::runtime_error);
}

TEST(ExportReport, CountsAndMeasures)
{
    Hand hand;
    hand.box(1000, 2000, 500);
    Model model = hand.editor.document.model();
    Definition part = model.root();
    part.kind = Definition::Kind::Component;
    part.name = "=Shelf, \"oak\"";
    Material oak;
    oak.name = "Oak";
    const Id paint = model.materials.add(oak), made = model.definitions.add(std::make_shared<const Definition>(std::move(part)));
    Definition root;
    Instance one;
    one.definition = made;
    root.instances.add(one);
    one.at = Transform::translation({5000, 0, 0});
    root.instances.add(one);
    one.at = Transform::translation({9000, 0, 0}) * Transform::scaling({}, {2, 1, 1});
    one.material = paint;
    root.instances.add(one);
    one.hidden = true;
    root.instances.add(one);
    model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
    const auto files = exports::toReport(model, "list");
    ASSERT_EQ(files.size(), 1U);
    EXPECT_EQ(files[0].name, "list.csv");
    const std::string text(files[0].data.begin() + 3, files[0].data.end());
    EXPECT_EQ(text, "Kind,Name,Layer,Material,Quantity,Width (mm),Depth (mm),Height (mm),Area (m2),Volume (m3)\r\n"
                    "Component,\"'=Shelf, \"\"oak\"\"\",Layer0,,2,1000,2000,500,7,1\r\n"
                    "Component,\"'=Shelf, \"\"oak\"\"\",Layer0,Oak,1,2000,2000,500,12,2\r\n"
                    "Material,Default,,,,,,,14,\r\n"
                    "Material,Oak,,,,,,,12,\r\n");
}
