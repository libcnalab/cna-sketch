// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <ctime>
#include <cstring>
#include <filesystem>
#include <limits>
#include <random>

#include "Hand.hpp"
#include "core/Commands.hpp"
#include "core/Export.hpp"
#include "core/File.hpp"
#include "core/Image.hpp"
#include "core/Library.hpp"
#include "core/ObjImport.hpp"

using namespace sketch;

namespace
{
    Bytes bytes(const std::string& text) { return {text.begin(), text.end()}; }
    imports::Imported read(const std::string& text, imports::ObjOptions options = {1, false, true}, const std::map<std::string, std::string>& files = {})
    {
        return imports::fromObj(bytes(text), options, [&](const std::string& name) -> std::optional<Bytes> {
            const auto at = files.find(name);
            return at == files.end() ? std::nullopt : std::optional(bytes(at->second));
        });
    }
    /// Writes a model and reads it again.
    imports::Imported there(const Model& model, const exports::ObjOptions& options)
    {
        const auto files = exports::toObj(model, "model", options);
        return imports::fromObj(files.front().data, {options.unit, options.yUp, true}, [&](const std::string& name) -> std::optional<Bytes> {
            for (const auto& file : files)
                if (file.name == name)
                    return file.data;
            return std::nullopt;
        });
    }
    double areaOf(const Model& model)
    {
        double sum = 0;
        for (const Id m : model.materials.ids())
            sum += commands::areaOf(model, m);
        return sum + commands::areaOf(model, NONE);
    }
    /// Of the vertices themselves; Model::bounds() is generous with what is turned.
    Box extentOf(const Model& model, Id definition = Model::ROOT, const Transform& at = {})
    {
        Box box;
        const Definition& d = model.definition(definition);
        for (const Id v : d.mesh.vertices.ids())
            box.add(at.point(d.mesh.position(v)));
        for (const Id i : d.instances.ids())
            if (const Box inner = extentOf(model, d.instances[i].definition, at * d.instances[i].at); !inner.isEmpty())
            {
                box.add(inner.low);
                box.add(inner.high);
            }
        return box;
    }
    const std::string CUBE = "v 0 0 0\nv 100 0 0\nv 100 100 0\nv 0 100 0\nv 0 0 100\nv 100 0 100\nv 100 100 100\nv 0 100 100\n";
}

TEST(ImportObj, ACubeOfTriangles)
{
    const auto all = read(CUBE + "f 1 4 3\nf 1 3 2\nf 5 6 7\nf 5 7 8\nf 1 2 6\nf 1 6 5\nf 2 3 7\nf 2 7 6\nf -5 -6 -2\nf -5 -2 -1\nf 4 1 5\nf 4 5 8\n");
    const Mesh& mesh = all.model.root().mesh;
    EXPECT_TRUE(mesh.problems().empty()) << mesh.problems().front();
    EXPECT_EQ(mesh.faces.size(), 6U);
    EXPECT_EQ(mesh.edges.size(), 12U);
    EXPECT_TRUE(mesh.isSolid());
    EXPECT_NEAR(mesh.volume(), 1e6, 1e-6);
    EXPECT_EQ(all.faces, 6U);
    const auto parted = read(CUBE + "f 1 4 3\nf 1 3 2\n", {1, false, false});
    EXPECT_EQ(parted.model.root().mesh.faces.size(), 2U);
}

TEST(ImportObj, WhatStandsOnAFlatSurfaceStays)
{
    // A square of eight triangles around its middle, with a wall from the middle to a border.
    const std::string file = "v 0 0 0\nv 50 0 0\nv 100 0 0\nv 100 50 0\nv 100 100 0\nv 50 100 0\nv 0 100 0\nv 0 50 0\nv 50 50 0\nv 50 0 40\nv 50 50 40\n"
                             "f 9 1 2\nf 9 2 3\nf 9 3 4\nf 9 4 5\nf 9 5 6\nf 9 6 7\nf 9 7 8\nf 9 8 1\n";
    EXPECT_EQ(read(file).model.root().mesh.faces.size(), 1U);
    const auto all = read(file + "f 2 9 11 10\n");
    const Mesh& mesh = all.model.root().mesh;
    EXPECT_TRUE(mesh.problems().empty());
    double flat = 0, upright = 0;
    for (const Id f : mesh.faces.ids())
        (std::abs(mesh.faces[f].plane.normal.z) > 0.5 ? flat : upright) += mesh.area(f);
    EXPECT_NEAR(flat, 10000, 1e-6);
    EXPECT_NEAR(upright, 2000, 1e-6);
}

TEST(ImportObj, WhatFilesLookLike)
{
    // Units, Y up, comments, lines that go on, objects, faces that are not flat or no faces at all.
    const auto all = read("# made by hand\r\nmtllib none.mtl\r\no first\r\nv 0 0 0 1.0\r\nv 1 0 0\r\nv 1 0 -1\r\nv 0 0.5 -1\r\nusemtl blue paint\r\nf 1// 2// \\\r\n 3// 4//\r\nf 1 1 2\r\no second\r\ng second\r\nl 1 2 3\r\n", {1000, true, true});
    ASSERT_EQ(all.model.root().instances.size(), 2U);
    EXPECT_EQ(all.skipped, 1U);
    ASSERT_EQ(all.missing.size(), 1U);
    EXPECT_EQ(all.missing.front(), "none.mtl");
    const Definition& first = all.model.definition(all.model.root().instances[0].definition);
    EXPECT_EQ(first.name, "first");
    EXPECT_EQ(first.mesh.faces.size(), 2U) << "four corners that are not flat";
    EXPECT_NEAR(first.mesh.bounds().high.z, 500, 1e-9);
    EXPECT_NEAR(first.mesh.bounds().high.y, 1000, 1e-9);
    EXPECT_NE(all.model.findMaterial("blue paint"), NONE);
    EXPECT_EQ(all.model.definition(all.model.root().instances[1].definition).mesh.edges.size(), 2U);

    EXPECT_THROW((void)read("hello"), std::runtime_error);
    EXPECT_THROW((void)read("v 0 0 0\nf 1 2 3\n"), std::runtime_error);
    EXPECT_THROW((void)read(CUBE + "f 1 2 3\n", {1e9, false, true}), std::runtime_error);
}

TEST(ImportObj, MaterialsAndRoundEdges)
{
    const auto all = read("mtllib a.mtl\n" + CUBE + "vn 0 0 1\nvn 1 0 0\nusemtl clear\nf 5//1 6//1 7//1 8//1\nf 2//1 3//1 7//1 6//1\nusemtl red\nf 1//2 2//2 6//2 5//2\n", {1, false, true}, {{"a.mtl", "newmtl clear\nKd 0 0.5 1\nd 0.4\nnewmtl red\nKd 1 0 0\n"}});
    const Id clear = all.model.findMaterial("clear"), red = all.model.findMaterial("red");
    ASSERT_NE(clear, NONE);
    EXPECT_EQ(all.model.materials[clear].color, (Color{0, 128, 255, 102}));
    EXPECT_EQ(all.model.materials[red].color, (Color{255, 0, 0, 255}));
    const Mesh& mesh = all.model.root().mesh;
    int soft = 0;
    for (const Id e : mesh.edges.ids())
        soft += mesh.edges[e].soft ? 1 : 0;
    EXPECT_EQ(soft, 1) << "only where the lights agree";
}

TEST(ImportObj, WhatWasExportedComesBack)
{
    int tested = 0;
    for (const auto& entry : library::components())
        {
            SCOPED_TRACE(entry.name);
            const Model model = entry.build();
            for (const exports::ObjOptions& options : {exports::ObjOptions{1000, true, false, false, true}, exports::ObjOptions{1, false, true, false, false}})
            {
                const auto back = there(model, options);
                EXPECT_TRUE(back.missing.empty());
                for (const Id d : back.model.definitions.ids())
                    EXPECT_TRUE(back.model.definition(d).mesh.problems().empty()) << back.model.definition(d).mesh.problems().front();
                const Box a = extentOf(model), b = extentOf(back.model);
                EXPECT_LT(distance(a.low, b.low), 0.1);
                EXPECT_LT(distance(a.high, b.high), 0.1);
                EXPECT_NEAR(areaOf(back.model) / areaOf(model), 1, 0.01);
                ++tested;
            }
        }
    EXPECT_GT(tested, 40);
}

TEST(ImportObj, TexturesLieWhereTheyLay)
{
    Hand hand;
    hand.box(1000, 700, 500);
    Document& document = hand.editor.document;
    const auto& entry = *std::ranges::find_if(library::materials(), [](const auto& one) { return !one.material.texture.empty(); });
    document.begin("Paint");
    document.change().textures[entry.material.texture] = std::make_shared<const Bytes>(library::pictureOf(entry.material));
    const Id wood = document.change().materials.add(entry.material);
    for (const Id f : document.mesh().faces.ids())
        document.mesh().faces[f].look.front = wood;
    document.commit();
    for (const Id f : hand.mesh().faces.ids().list())
        commands::turnTexture(document, {f, false}, 30);
    const auto back = there(document.model(), {1000, true, true, false, false});
    const Mesh& mesh = back.model.root().mesh;
    ASSERT_EQ(mesh.faces.size(), 6U);
    const Material& material = back.model.materials[mesh.faces[*mesh.faces.ids().begin()].look.front];
    EXPECT_FALSE(material.texture.empty());
    EXPECT_NEAR(material.width, entry.material.width, 0.5);
    EXPECT_NEAR(material.height, entry.material.height, 0.5);
    for (const Id f : mesh.faces.ids())
        for (const Id g : hand.mesh().faces.ids())
        {
            const Face &a = mesh.faces[f], &b = hand.mesh().faces[g];
            if (dot(a.plane.normal, b.plane.normal) < 0.99)
                continue;
            const TexturePins p = pinsOf(a.plane, a.look.frontPlacement, false), q = pinsOf(b.plane, b.look.frontPlacement, false);
            EXPECT_LT(length(normalized(p.right - p.origin) - normalized(q.right - q.origin)), 0.01);
            const double tiles = dot(p.origin - q.origin, normalized(q.right - q.origin)) / material.width;
            EXPECT_LT(std::abs(tiles - std::round(tiles)), 0.01);
        }
}

TEST(ImportObj, LargeOnesInTime)
{
    std::string text;
    constexpr int N = 150;
    for (int y = 0; y <= N; ++y)
        for (int x = 0; x <= N; ++x)
            text += "v " + std::to_string(x * 100) + " " + std::to_string(y * 100) + " " + std::to_string((x * 7 + y * 13) % 50) + "\n";
    for (int y = 0; y < N; ++y)
        for (int x = 0; x < N; ++x)
        {
            const int a = y * (N + 1) + x + 1;
            text += "f " + std::to_string(a) + " " + std::to_string(a + 1) + " " + std::to_string(a + N + 2) + "\nf " + std::to_string(a) + " " + std::to_string(a + N + 2) + " " + std::to_string(a + N + 1) + "\n";
        }
    // The time of the processor: others may keep the computer busy.
    const std::clock_t start = std::clock();
    const auto all = read(text);
    EXPECT_GT(all.faces, 5000U);
    EXPECT_LT(all.faces, 45000U);
    EXPECT_NEAR(all.model.root().mesh.bounds().high.x, N * 100.0, 1e-6);
    EXPECT_LT(static_cast<double>(std::clock() - start) / CLOCKS_PER_SEC, 20);
}

namespace
{
    /// Writes a model as COLLADA and reads it again.
    imports::Imported thereAsCollada(const Model& model, const exports::ColladaOptions& options = {})
    {
        const auto files = exports::toCollada(model, "model", options);
        return imports::fromCollada(files.front().data, true, [&](const std::string& name) -> std::optional<Bytes> {
            for (const auto& file : files)
                if (file.name == name)
                    return file.data;
            return std::nullopt;
        });
    }
    imports::Imported readCollada(const std::string& text)
    {
        return imports::fromCollada(bytes(text), true, [](const std::string&) -> std::optional<Bytes> { return std::nullopt; });
    }
}

TEST(Collada, ThereAndBack)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.box(600, 400, 300);
    Image picture{2, 1, {255, 0, 0, 255, 0, 0, 255, 255}};
    const Id paint = [&] {
        document.begin("Paint");
        Model& model = document.change();
        model.textures["a b.png"] = std::make_shared<const Bytes>(encodePng(picture));
        const Id m = model.materials.add({"Red & <blue>", {200, 100, 50, 128}, "a b.png", 200, 100});
        FaceLook& look = document.edit(Model::ROOT).mesh.faces[*document.activeContent().mesh.faces.ids().begin()].look;
        look.front = look.back = m; // painted on one side only, both show it afterwards
        document.commit();
        return m;
    }();
    hand.editor.selectAll();
    const Id component = commands::makeInstance(document, Definition::Kind::Component, "Crate No. 1");
    ASSERT_NE(component, NONE);
    document.begin("Copy");
    Instance other = document.model().root().instances[component];
    other.at = Transform::translation({1000, 0, 0}) * Transform::rotation({}, Z_AXIS, 0.5) * Transform::scaling({}, {1, 2, 1});
    other.name = "The second";
    document.edit(Model::ROOT).instances.add(other);
    document.commit();

    const auto back = thereAsCollada(document.model());
    ASSERT_EQ(back.model.root().instances.size(), 2U);
    EXPECT_TRUE(back.missing.empty());
    std::set<Id> kinds;
    std::set<std::string> names;
    for (const Id i : back.model.root().instances.ids())
    {
        kinds.insert(back.model.root().instances[i].definition);
        names.insert(back.model.root().instances[i].name);
    }
    ASSERT_EQ(kinds.size(), 1U) << "a component is there once";
    EXPECT_TRUE(names.contains("The second"));
    const Definition& crate = back.model.definition(*kinds.begin());
    EXPECT_EQ(crate.kind, Definition::Kind::Component);
    EXPECT_EQ(crate.name, "Crate No. 1");
    EXPECT_TRUE(crate.mesh.problems().empty());
    EXPECT_EQ(crate.mesh.faces.size(), 6U);
    EXPECT_EQ(crate.mesh.edges.size(), 12U);
    EXPECT_TRUE(crate.mesh.isSolid());
    EXPECT_NEAR(crate.mesh.volume(), 600.0 * 400 * 300, 1);
    const Box was = extentOf(document.model()), is = extentOf(back.model);
    EXPECT_NEAR(length(was.low - is.low), 0, 1e-3);
    EXPECT_NEAR(length(was.high - is.high), 0, 1e-3);

    const Id red = back.model.findMaterial("Red & <blue>");
    ASSERT_NE(red, NONE);
    EXPECT_EQ(back.model.materials[red].color.a, 128);
    EXPECT_NEAR(back.model.materials[red].width, 200, 1e-2);
    EXPECT_NEAR(back.model.materials[red].height, 100, 1e-2);
    EXPECT_EQ(back.model.textures.size(), 1U);
    EXPECT_EQ(back.model.materials.size(), 1U) << "what is not painted stays so";
    EXPECT_NEAR(commands::areaOf(back.model, red), commands::areaOf(document.model(), paint), 1);
}

TEST(Collada, WhatFilesLookLike)
{
    // Inches, Y up, a face with a hole, a strip, a material by way of its binding, two nodes around each other.
    const std::string file = R"(<?xml version="1.0"?>
<!DOCTYPE COLLADA [ <!ELEMENT a (b)> ]>
<c:COLLADA xmlns:c="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1"><!-- by hand -->
<asset><unit meter="0.0254" name="inch"/><up_axis>Y_UP</up_axis></asset>
<library_effects><effect id="e"><profile_COMMON><technique sid="t"><phong><diffuse><color>1 0.5 0 1</color></diffuse>
<transparent opaque="RGB_ZERO"><color>1 1 1 1</color></transparent><transparency><float>0.25</float></transparency></phong></technique></profile_COMMON></effect></library_effects>
<library_materials><material id="m" name="Orange"><instance_effect url="#e"/></material></library_materials>
<library_geometries><geometry id="g"><mesh>
<source id="p"><float_array id="pa" count="24">0 0 0  10 0 0  10 10 0  0 10 0  2 2 0  2 4 0  4 4 0  4 2 0</float_array><technique_common><accessor source="#pa" count="8" stride="3"/></technique_common></source>
<vertices id="v"><input semantic="POSITION" source="#p"/></vertices>
<polygons material="paint" count="1"><input semantic="VERTEX" source="#v" offset="0"/><ph><p>0 1 2 3</p><h>4 5 6 7</h></ph></polygons>
</mesh></geometry>
<geometry id="s"><mesh>
<source id="q"><float_array id="qa" count="12">0 0 0  1 0 0  0 1 0  1 1 0</float_array><technique_common><accessor source="#qa" count="4" stride="3"/></technique_common></source>
<vertices id="w"><input semantic="POSITION" source="#q"/></vertices>
<tristrips count="1"><input semantic="VERTEX" source="#w" offset="0"/><p>0 1 2 3</p></tristrips>
</mesh></geometry></library_geometries>
<library_visual_scenes><visual_scene id="vs">
<node id="a" name="Outer"><translate>0 0 -10</translate><rotate>0 1 0 90</rotate>
<instance_geometry url="#g"><bind_material><technique_common><instance_material symbol="paint" target="#m"/></technique_common></bind_material></instance_geometry>
<node name="Inner"><scale>2 2 2</scale><instance_geometry url="#s"/></node></node>
</visual_scene></library_visual_scenes><scene><instance_visual_scene url="#vs"/></scene></c:COLLADA>)";
    const auto all = readCollada(file);
    ASSERT_EQ(all.model.root().instances.size(), 1U);
    const Instance outer = all.model.root().instances[*all.model.root().instances.ids().begin()];
    const Definition& content = all.model.definition(outer.definition);
    EXPECT_EQ(content.name, "Outer");
    ASSERT_EQ(content.mesh.faces.size(), 1U);
    const Face& face = content.mesh.faces[*content.mesh.faces.ids().begin()];
    EXPECT_EQ(face.holes.size(), 1U);
    EXPECT_NEAR(content.mesh.area(*content.mesh.faces.ids().begin()), 96 * 25.4 * 25.4, 1e-3);
    EXPECT_EQ(all.model.materials[face.look.front].name, "Orange");
    EXPECT_EQ(all.model.materials[face.look.front].color, (Color{255, 128, 0, 191}));
    ASSERT_EQ(content.instances.size(), 1U);
    const Instance inner = content.instances[*content.instances.ids().begin()];
    EXPECT_EQ(inner.name, "Inner");
    EXPECT_EQ(all.model.definition(inner.definition).mesh.faces.size(), 1U) << "a square of a strip of two triangles";
    // Up is the third axis, away from the viewer the second one; 90 degrees about the axis that points up.
    EXPECT_NEAR(length(outer.at.point({254, 0, 254}) - Vec3{0, 508, 254}), 0, 1e-6);
    EXPECT_NEAR(length(inner.at.point({1, 1, 1}) - Vec3{2, 2, 2}), 0, 1e-9);
}

TEST(Collada, AsSketchUpWritesIt)
{
    // Every few faces are a geometry of their own, the inch is not quite one, and what is not painted has a material nevertheless.
    const auto geometry = [](const std::string& id, const std::string& places) {
        return "<geometry id=\"" + id + "\"><mesh><source id=\"" + id + "p\"><float_array id=\"" + id + "a\" count=\"9\">" + places + "</float_array><technique_common><accessor count=\"3\" source=\"#" + id + "a\" stride=\"3\"/></technique_common></source><vertices id=\"" + id +
               "v\"><input semantic=\"POSITION\" source=\"#" + id + "p\"/></vertices><triangles count=\"1\" material=\"Material2\"><input offset=\"0\" semantic=\"VERTEX\" source=\"#" + id + "v\"/><p>0 1 2</p></triangles></mesh></geometry>";
    };
    const auto use = [](const std::string& id) { return "<instance_geometry url=\"#" + id + "\"><bind_material><technique_common><instance_material symbol=\"Material2\" target=\"#m\"/></technique_common></bind_material></instance_geometry>"; };
    const auto all = readCollada("<COLLADA><asset><contributor><authoring_tool>SketchUp 8.0.16846</authoring_tool></contributor><unit meter=\"0.02539999969303608\"/><up_axis>Z_UP</up_axis></asset><library_visual_scenes><visual_scene id=\"s\"><node name=\"SketchUp\">" + use("g") +
                                 "<node name=\"instance_0\"><matrix>1 0 0 10 0 1 0 0 0 0 1 0 0 0 0 1</matrix><instance_node url=\"#n\"/></node></node></visual_scene></library_visual_scenes><library_nodes><node id=\"n\" name=\"Thing\">" + use("g") + use("h") + "</node></library_nodes><library_geometries>" +
                                 geometry("g", "0 0 0 1 0 0 1 1 0") + geometry("h", "0 0 0 1 1 0 0 1 0") + "</library_geometries><library_materials><material id=\"m\" name=\"material\"/></library_materials><scene><instance_visual_scene url=\"#s\"/></scene></COLLADA>");
    EXPECT_TRUE(all.model.materials.empty());
    EXPECT_EQ(all.model.root().mesh.faces.size(), 1U);
    ASSERT_EQ(all.model.root().instances.size(), 1U);
    const Instance one = all.model.root().instances[*all.model.root().instances.ids().begin()];
    EXPECT_TRUE(one.name.empty());
    EXPECT_NEAR(one.at.t.x, 254, 1e-9);
    const Definition& thing = all.model.definition(one.definition);
    EXPECT_EQ(thing.name, "Thing");
    EXPECT_EQ(thing.kind, Definition::Kind::Component);
    EXPECT_EQ(thing.mesh.faces.size(), 1U) << "one square of two triangles in two geometries";
    EXPECT_EQ(thing.mesh.edges.size(), 4U);
}

TEST(Collada, DamagedFilesAreRefused)
{
    EXPECT_THROW((void)readCollada(""), std::runtime_error);
    EXPECT_THROW((void)readCollada("<x/>"), std::runtime_error);
    EXPECT_THROW((void)readCollada("<COLLADA/>"), std::runtime_error);
    EXPECT_THROW((void)readCollada("<COLLADA><asset></COLLADA>"), std::runtime_error);
    const auto scene = [](const std::string& nodes) { return "<COLLADA><library_nodes>" + nodes + "</library_nodes><library_visual_scenes><visual_scene><node><instance_node url=\"#a\"/></node></visual_scene></library_visual_scenes></COLLADA>"; };
    EXPECT_THROW((void)readCollada(scene("<node id=\"a\"><instance_node url=\"#a\"/></node>")), std::runtime_error);
    EXPECT_THROW((void)readCollada(scene("<node id=\"a\"><instance_node url=\"#a\"/><instance_node url=\"#a\"/></node>")), std::runtime_error);
    std::string deep;
    for (int i = 0; i < 100000; ++i)
        deep += "<a>";
    EXPECT_THROW((void)readCollada(deep), std::runtime_error);

    // Whatever is cut off or changed, it ends with a sentence and not with a crash.
    Hand hand;
    hand.box(600, 400, 300);
    const auto files = exports::toCollada(hand.editor.document.model(), "x");
    const std::string whole(files[0].data.begin(), files[0].data.end());
    unsigned seed = 7;
    for (int i = 0; i < 400; ++i)
    {
        std::string broken = whole;
        for (int k = 0; k < 4; ++k)
        {
            seed = seed * 1103515245U + 12345U;
            broken[(seed >> 8) % broken.size()] = "<>/#0 9-\"x"[(seed >> 4) % 10];
        }
        try
        {
            const auto all = readCollada(broken);
            for (const Id d : all.model.definitions.ids())
                EXPECT_TRUE(all.model.definition(d).mesh.problems().empty());
        }
        catch (const std::runtime_error&)
        {
        }
    }
}

namespace
{
    /// Pieces of a 3DS file.
    std::string word(unsigned v) { return {static_cast<char>(v & 255), static_cast<char>(v >> 8 & 255)}; }
    std::string real(float v)
    {
        std::string all(4, '\0');
        std::memcpy(all.data(), &v, 4);
        return all;
    }
    std::string chunk(unsigned kind, const std::string& content) { return word(kind) + word(static_cast<unsigned>(content.size() + 6)) + word(static_cast<unsigned>((content.size() + 6) >> 16)) + content; }
    const std::string ZERO(1, '\0');
    std::string threeDs()
    {
        // A tent: two slopes that are smooth to each other, a front that is not; the first slope is painted.
        std::string places = word(6), faces = word(5), smoothing;
        for (const auto& p : {Vec3{0, 0, 0}, {4, 0, 0}, {2, 0, 0.5}, {0, 3, 0}, {4, 3, 0}, {2, 3, 0.5}})
            places += real(static_cast<float>(p.x)) + real(static_cast<float>(p.y)) + real(static_cast<float>(p.z));
        for (const auto& f : {std::array{0U, 2U, 5U}, {0U, 5U, 3U}, {1U, 4U, 5U}, {1U, 5U, 2U}, {0U, 1U, 2U}})
            faces += word(f[0]) + word(f[1]) + word(f[2]) + word(7);
        for (const unsigned s : {1U, 1U, 3U, 3U, 4U})
            smoothing += word(s) + word(0);
        const std::string mesh = chunk(0x4110, places) + chunk(0x4120, faces + chunk(0x4130, "Paint" + ZERO + word(2) + word(0) + word(1)) + chunk(0x4150, smoothing));
        const std::string paint = chunk(0xAFFF, chunk(0xA000, "Paint" + ZERO) + chunk(0xA020, chunk(0x0011, "\x10\x20\x30")) + chunk(0xA050, chunk(0x0030, word(25))));
        return chunk(0x4D4D, chunk(0x0002, word(3) + word(0)) + chunk(0x3D3D, chunk(0x4000, "Tent" + ZERO + chunk(0x4100, mesh)) + paint));
    }
    imports::Imported read3ds(const std::string& file)
    {
        return imports::from3ds(bytes(file), {1000, false, true}, [](const std::string&) -> std::optional<Bytes> { return std::nullopt; });
    }
}

TEST(Import3ds, ATent)
{
    const auto all = read3ds(threeDs());
    const Mesh& mesh = all.model.root().mesh;
    EXPECT_TRUE(mesh.problems().empty());
    ASSERT_EQ(mesh.faces.size(), 3U);
    const Box box = extentOf(all.model);
    EXPECT_NEAR(length(box.high - Vec3{4000, 3000, 500}), 0, 1e-3);
    ASSERT_EQ(all.model.materials.size(), 1U);
    const Id paint = all.model.findMaterial("Paint");
    ASSERT_NE(paint, NONE);
    EXPECT_EQ(all.model.materials[paint].color, (Color{16, 32, 48, 191}));
    std::size_t soft = 0, painted = 0;
    for (const Id e : mesh.edges.ids())
        soft += mesh.edges[e].soft ? 1U : 0U;
    for (const Id f : mesh.faces.ids())
        painted += mesh.faces[f].look.front == paint ? 1U : 0U;
    EXPECT_EQ(soft, 1U) << "the ridge";
    EXPECT_EQ(painted, 1U);
}

TEST(Import3ds, SomeProgramsWriteItWithYUp)
{
    const auto all = imports::from3ds(bytes(threeDs()), {1000, true, true}, [](const std::string&) -> std::optional<Bytes> { return std::nullopt; });
    const Box box = extentOf(all.model);
    EXPECT_NEAR(length(box.high - box.low - Vec3{4000, 500, 3000}), 0, 1e-3) << "what was deep is high";
    EXPECT_TRUE(all.model.root().mesh.problems().empty());
}

TEST(Import3ds, TheTextureIsRepeated)
{
    const Bytes png = encodePng(Image{2, 2, std::vector<std::uint8_t>(16, 255)});
    const auto square = [&](const std::string& lies) {
        std::string places = word(4), at = word(4), faces = word(2);
        for (const auto& p : {Vec2{0, 0}, {1, 0}, {1, 1}, {0, 1}})
        {
            places += real(static_cast<float>(p.x)) + real(0) + real(static_cast<float>(p.y));
            at += real(static_cast<float>(p.x)) + real(static_cast<float>(p.y));
        }
        faces += word(0) + word(1) + word(2) + word(7) + word(0) + word(2) + word(3) + word(7) + chunk(0x4130, "Paint" + ZERO + word(2) + word(0) + word(1));
        const std::string mesh = chunk(0x4110, places) + chunk(0x4140, at) + chunk(0x4120, faces);
        const std::string painted = chunk(0xAFFF, chunk(0xA000, "Paint" + ZERO) + chunk(0xA200, chunk(0xA300, "A.PNG" + ZERO) + lies));
        const auto all = imports::from3ds(bytes(chunk(0x4D4D, chunk(0x3D3D, chunk(0x4000, "One" + ZERO + chunk(0x4100, mesh)) + painted))), {1000, false, true}, [&](const std::string&) { return std::optional(png); });
        const Mesh& made = all.model.root().mesh;
        EXPECT_EQ(made.faces.size(), 1U);
        const Id f = *made.faces.ids().begin();
        const TexturePins pins = pinsOf(made.faces[f].plane, made.faces[f].look.frontPlacement, false);
        const Vec3 right = pins.right - pins.origin, up = pins.up - pins.origin;
        const double area = right.x * up.z - right.z * up.x;
        const Material& paint = all.model.materials[all.model.findMaterial("Paint")];
        std::vector<Vec2> uv;
        for (const Vec3 p : {Vec3{0, 0, 0}, {1000, 0, 0}, {0, 0, 1000}})
        {
            const Vec3 d = p - pins.origin;
            uv.push_back({(d.x * up.z - d.z * up.x) / area * 1000 / paint.width, (right.x * d.z - right.z * d.x) / area * 1000 / paint.height});
        }
        return uv;
    };
    const auto near = [](Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y) < 1e-5; };
    const auto once = square(""), often = square(chunk(0xA354, real(2)) + chunk(0xA356, real(4)) + chunk(0xA358, real(0.25F))), turned = square(chunk(0xA35C, real(90)));
    EXPECT_TRUE(near(once[1] - once[0], {1, 0}) && near(once[2] - once[0], {0, 1}));
    EXPECT_TRUE(near(often[1] - often[0], {2, 0}) && near(often[2] - often[0], {0, 4}));
    const auto whole = [](double v) { return std::abs(v - std::round(v)) < 1e-5; };
    EXPECT_TRUE(whole(often[0].x) && whole(often[0].y + 0.5)) << "a quarter to the side, and half a picture up as four of them have the middle in common";
    EXPECT_TRUE(near(turned[1] - turned[0], {0, -1}) && near(turned[2] - turned[0], {1, 0}));
    const auto broken = square(chunk(0xA354, real(std::numeric_limits<float>::infinity())) + chunk(0xA356, real(0)));
    EXPECT_TRUE(near(broken[1] - broken[0], {1, 0}));
}

TEST(ImportFiles, WhatAFileNamesIsFound)
{
    const auto at = std::filesystem::temp_directory_path() / ("cna-sketch-test-" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(at / "Maps");
    file::writeBytes(at / "Maps" / "Wall.jpg", Bytes{1});
    file::writeBytes(at / "roof.png", Bytes{2});
    file::writeBytes(at / "ROOF.png", Bytes{3});
    const auto model = at / "model.3ds";
    EXPECT_EQ(file::readNamed(model, "Maps/Wall.jpg"), Bytes{1});
    EXPECT_EQ(file::readNamed(model, "MAPS/WALL.JPG"), Bytes{1});
    EXPECT_EQ(file::readNamed(model, "roof.png"), Bytes{2}) << "the one that is written the same way";
    EXPECT_EQ(file::readNamed(model, "ROOF.png"), Bytes{3});
    EXPECT_EQ(file::readNamed(model, "C:/3DSMAX/MAPS/roof.png"), Bytes{2}) << "a place on another computer";
    EXPECT_FALSE(file::readNamed(model, "wall.jpg"));
    EXPECT_FALSE(file::readNamed(model, "Maps"));
    EXPECT_FALSE(file::readNamed(model, "Maps/"));
    EXPECT_FALSE(file::readNamed(model, ""));
    std::filesystem::remove_all(at);
}

TEST(Import3ds, DamagedFilesAreRefused)
{
    EXPECT_THROW((void)read3ds(""), std::runtime_error);
    EXPECT_THROW((void)read3ds("solid cube"), std::runtime_error);
    EXPECT_THROW((void)read3ds(chunk(0x4D4D, "")), std::runtime_error);
    const std::string whole = threeDs();
    unsigned seed = 3;
    for (std::size_t i = 0; i < 2000; ++i)
    {
        std::string broken = i < whole.size() ? whole.substr(0, i) : whole;
        for (int k = 0; i >= whole.size() && k < 3; ++k)
        {
            seed = seed * 1103515245U + 12345U;
            broken[(seed >> 8) % broken.size()] = static_cast<char>(seed >> 20);
        }
        try
        {
            EXPECT_TRUE(read3ds(broken).model.root().mesh.problems().empty());
        }
        catch (const std::runtime_error&)
        {
        }
    }
}

namespace
{
    double hill(int x, int y) { return std::round(200 + 150 * std::exp(-((x - 28) * (x - 28) + (y - 10) * (y - 10)) / 60.0) + 1.5 * y); }
    std::string text(const char* format, auto... values)
    {
        std::array<char, 64> made{};
        std::snprintf(made.data(), made.size(), format, values...);
        std::string all(made.data());
        std::ranges::replace(all, 'E', 'D');
        return all;
    }
    std::string filled(std::string record)
    {
        record.resize(1024, ' ');
        return record;
    }
    /// 41 profiles of 31 heights, every 30 m. SketchUp 8 reads a file like this one.
    std::string dem(int missing = -1)
    {
        std::string head = "HILL";
        head.resize(144, ' ');
        for (const int v : {1, 1, 1, 13})
            head += text("%6d", v);
        for (int i = 0; i < 15; ++i)
            head += text("%24.15E", 0.0);
        for (const int v : {2, 2, 4})
            head += text("%6d", v);
        for (int i = 0; i < 11; ++i)
            head += text("%24.15E", 0.0);
        head += text("%6d", 0) + text("%12.6E", 30.0) + text("%12.6E", 30.0) + text("%12.6E", 1.0) + text("%6d", 1) + text("%6d", 41);
        std::string all = filled(head);
        for (int x = 0; x < 41; ++x)
        {
            std::string one = text("%6d", 1) + text("%6d", x + 1) + text("%6d", 31) + text("%6d", 1) + text("%24.15E", 500000 + x * 30.0) + text("%24.15E", 4400000.0);
            for (int i = 0; i < 3; ++i)
                one += text("%24.15E", 0.0);
            for (int y = 0; y < 31; ++y)
                one += text("%6d", x < missing ? -32767 : static_cast<int>(hill(x, y)));
            all += filled(one);
        }
        return all;
    }
}

TEST(ImportGround, ADigitalElevationModel)
{
    const auto all = imports::heightsOf(bytes(dem()));
    ASSERT_EQ(all.columns, 41);
    ASSERT_EQ(all.rows, 31);
    EXPECT_NEAR(all.stepX, 30000, 1e-6);
    for (int x = 0; x < 41; ++x)
        for (int y = 0; y < 31; ++y)
            ASSERT_NEAR(all.up[all.at(x, y)], hill(x, y) * 1000, 1e-6);
    // Few points already come near to it, more of them nearer, all of them exactly.
    double before = 1e9;
    for (const std::size_t points : {60U, 250U, 5000U})
    {
        const Mesh mesh = imports::groundOf(all, points);
        EXPECT_TRUE(mesh.problems().empty());
        EXPECT_LE(mesh.vertices.size(), points);
        double area = 0, worst = 0;
        for (const Id f : mesh.faces.ids())
        {
            EXPECT_GT(mesh.faces[f].plane.normal.z, 0);
            area += mesh.area(f) * mesh.faces[f].plane.normal.z;
            const auto corners = mesh.points(mesh.faces[f].outer);
            for (int x = 0; x < 41; ++x)
                for (int y = 0; y < 31; ++y)
                {
                    const Plane& plane = mesh.faces[f].plane;
                    const Vec3 p{x * 30000.0, y * 30000.0, (plane.offset - plane.normal.x * x * 30000.0 - plane.normal.y * y * 30000.0) / plane.normal.z};
                    if (mesh.faceContains(f, p))
                        worst = std::max(worst, std::abs(p.z - hill(x, y) * 1000));
                }
        }
        EXPECT_NEAR(area, 1.2e6 * 0.9e6, 1);
        EXPECT_LT(worst, before) << points;
        before = worst;
    }
    EXPECT_LT(before, 1.5);
}

TEST(ImportGround, WhereNothingIsKnownIsNoGround)
{
    const Mesh mesh = imports::groundOf(imports::heightsOf(bytes(dem(12))), 500);
    EXPECT_NEAR(mesh.bounds().low.x, 12 * 30000, 1e-6);
    // A hole in the middle.
    std::string file = "ncols 9\nnrows 9\nxllcorner 100\nyllcorner 100\ncellsize 10\nNODATA_value -9999\n";
    for (int y = 0; y < 9; ++y)
        for (int x = 0; x < 9; ++x)
            file += (x > 2 && x < 6 && y > 2 && y < 6 ? "-9999" : std::to_string((x * 7 + y * 5) % 4) + ".5") + (x == 8 ? "\n" : " ");
    const auto all = imports::heightsOf(bytes(file));
    EXPECT_NEAR(all.up[all.at(0, 8)], 500, 1e-9) << "the first line is in the north";
    const Mesh holed = imports::groundOf(all, 1000);
    EXPECT_TRUE(holed.problems().empty());
    double area = 0;
    for (const Id f : holed.faces.ids())
        area += holed.area(f) * holed.faces[f].plane.normal.z;
    EXPECT_LT(area, 80000.0 * 80000 - 20000.0 * 20000 + 1);
    EXPECT_GT(area, 0.6 * 80000 * 80000);
}

TEST(ImportGround, FlatGroundNeedsFourPoints)
{
    std::string file = "NCOLS 50\nNROWS 40\nXLLCENTER 14.4\nYLLCENTER 50\nCELLSIZE 0.001\n";
    for (int i = 0; i < 2000; ++i)
        file += "250 ";
    const auto read = imports::fromHeights(bytes(file), {1000, true});
    const Mesh& mesh = read.model.root().mesh;
    EXPECT_EQ(mesh.vertices.size(), 4U);
    EXPECT_NEAR(mesh.bounds().high.z, 0, 1e-9);
    // Degrees: 49 of a thousandth to the east at 50 degrees north.
    EXPECT_NEAR(mesh.bounds().high.x, 49 * 71.52e3, 100e3);
    EXPECT_NEAR(mesh.bounds().high.y, 39 * 111.13e3, 1e3);
}

TEST(ImportGround, IsPaintedByHeight)
{
    const auto read = imports::fromHeights(bytes(dem()), {300, false, true});
    const Mesh& mesh = read.model.root().mesh;
    ASSERT_EQ(read.model.materials.size(), 1U);
    const Material& material = read.model.materials[*read.model.materials.ids().begin()];
    const auto picture = decodeImage(*read.model.textures.at(material.texture));
    ASSERT_TRUE(picture);
    const auto colorOver = [&](double x, double y) {
        for (const Id f : mesh.faces.ids())
        {
            const Plane& plane = mesh.faces[f].plane;
            const Vec3 p{x, y, (plane.offset - plane.normal.x * x - plane.normal.y * y) / plane.normal.z};
            if (!mesh.faceContains(f, p))
                continue;
            const Vec2 at = mesh.faces[f].look.frontPlacement->at(onPlane(PlaneFrame(plane), p));
            EXPECT_TRUE(at.x > 0 && at.y > 0 && at.x < material.width && at.y < material.height);
            const int column = static_cast<int>(at.x / material.width * picture->width), row = static_cast<int>((1 - at.y / material.height) * picture->height);
            return static_cast<int>(picture->rgba[static_cast<std::size_t>((row * picture->width + column) * 4)]);
        }
        return -1;
    };
    // The top is nearly white, what is low is green, and the corners belong to no other tile.
    EXPECT_GT(colorOver(28 * 30000.0, 10 * 30000.0), 225);
    EXPECT_NEAR(colorOver(1, 1), 74, 3);
    EXPECT_GT(colorOver(1, 30 * 30000.0 - 1), 90);
}

TEST(ImportGround, DamagedFilesAreRefused)
{
    for (const std::string file : {"", "ncols", "ncols 5\nnrows 5\ncellsize 1\n1 2 3", "ncols 1e9\nnrows 1e9\ncellsize 1\n", "ncols 3\nnrows 3\ncellsize 0\n1 2 3 4 5 6 7 8 9", "nonsense"})
        EXPECT_THROW((void)imports::fromHeights(bytes(file), {}), std::runtime_error) << file;
    const std::string whole = dem();
    unsigned seed = 11;
    for (std::size_t i = 0; i < 400; ++i)
    {
        std::string broken = i % 4 == 0 ? whole.substr(0, whole.size() * i / 400) : whole;
        for (int k = 0; i % 4 != 0 && k < 3; ++k)
        {
            seed = seed * 1103515245U + 12345U;
            broken[(seed >> 8) % (i % 2 == 0 ? broken.size() : 1200)] = static_cast<char>('0' + (seed >> 20) % 10);
        }
        try
        {
            EXPECT_TRUE(imports::fromHeights(bytes(broken), {100, false}).model.root().mesh.problems().empty());
        }
        catch (const std::runtime_error&)
        {
        }
    }
}

TEST(ImportFiles, LinesAloneAreCounted)
{
    const auto nothing = [](const std::string&) -> std::optional<Bytes> { return std::nullopt; };
    const auto obj = imports::fromObj(bytes("v 0 0 0\nv 1 0 0\nv 1 1 0\nl 1 2 3\n"), {1000, false, true}, nothing);
    EXPECT_EQ(obj.faces, 0U);
    EXPECT_EQ(obj.edges, 2U);
    const auto dae = imports::fromCollada(bytes(R"(<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1"><library_geometries><geometry id="g"><mesh>
        <source id="p"><float_array id="a" count="9">0 0 0 1 0 0 1 1 0</float_array><technique_common><accessor source="#a" count="3" stride="3"/></technique_common></source>
        <vertices id="v"><input semantic="POSITION" source="#p"/></vertices><lines count="2"><input semantic="VERTEX" source="#v" offset="0"/><p>0 1 1 2</p></lines></mesh></geometry></library_geometries>
        <library_visual_scenes><visual_scene id="s"><node><instance_geometry url="#g"/></node></visual_scene></library_visual_scenes><scene><instance_visual_scene url="#s"/></scene></COLLADA>)"), true, nothing);
    EXPECT_EQ(dae.faces, 0U);
    EXPECT_EQ(dae.edges, 2U);
}
