// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "Hand.hpp"
#include "core/Dxf.hpp"
#include "core/Export.hpp"
#include "core/File.hpp"
#include "core/ObjImport.hpp"

using namespace sketch;

namespace
{
    Bytes bytes(const std::string& text) { return {text.begin(), text.end()}; }
    std::string dxf(const std::string& entities, const std::string& before = {})
    {
        std::string text = before + "0 SECTION 2 ENTITIES " + entities + " 0 ENDSEC 0 EOF";
        std::ranges::replace(text, ' ', '\n');
        std::ranges::replace(text, '_', ' ');
        return text + "\n";
    }
    Model read(const std::string& entities, const std::string& before = {}, const imports::DxfOptions& options = {})
    {
        const auto all = imports::fromDxf(bytes(dxf(entities, before)), options);
        for (const Id id : all.model.definitions.ids())
        {
            const auto problems = all.model.definition(id).mesh.problems();
            EXPECT_TRUE(problems.empty()) << problems.front();
        }
        return all.model;
    }
    /// The area of all faces and the length of all hard edges that are seen, everywhere.
    std::pair<double, double> sums(const Model& model, Id definition = Model::ROOT, const Transform& at = {})
    {
        double area = 0, along = 0;
        const Definition& d = model.definition(definition);
        for (const Id f : d.mesh.faces.ids())
        {
            Mesh one = d.mesh.extract({}, {f});
            one.transform(at);
            for (const Id same : one.faces.ids())
                area += one.area(same);
        }
        for (const Id e : d.mesh.edges.ids())
            if (!d.mesh.edges[e].soft)
            {
                const auto [a, b] = d.mesh.ends(e);
                along += distance(at.point(a), at.point(b));
            }
        for (const Id i : d.instances.ids())
        {
            const auto [some, more] = sums(model, d.instances[i].definition, at * d.instances[i].at);
            area += some;
            along += more;
        }
        return {area, along};
    }
    std::size_t curvesOf(const Mesh& mesh, Curve::Kind kind)
    {
        std::size_t count = 0;
        for (const Id c : mesh.curves.ids())
            count += mesh.curves[c].kind == kind ? 1 : 0;
        return count;
    }
}

TEST(Dxf, Colors)
{
    EXPECT_EQ(dxf::colorOf(1), (Color{255, 0, 0, 255}));
    EXPECT_EQ(dxf::colorOf(10), (Color{255, 0, 0, 255}));
    EXPECT_EQ(dxf::colorOf(50), (Color{255, 255, 0, 255}));
    EXPECT_EQ(dxf::colorOf(90), (Color{0, 255, 0, 255}));
    EXPECT_EQ(dxf::colorOf(170), (Color{0, 0, 255, 255}));
    EXPECT_EQ(dxf::colorOf(30), (Color{255, 127, 0, 255}));
    EXPECT_EQ(dxf::colorOf(11), (Color{255, 127, 127, 255}));
    for (int i = 8; i < 256; ++i)
        EXPECT_EQ(dxf::colorOf(dxf::nearestTo(dxf::colorOf(i))), dxf::colorOf(i)) << i;
}

TEST(Dxf, LinesArcsAndCircles)
{
    const Model model = read("0 LINE 8 Walls 10 0 20 0 11 4 21 0 0 LINE 8 Walls 10 4 20 0 11 4 21 3 0 LINE 8 Walls 10 2 20 -1 11 2 21 1 "
                             "0 CIRCLE 8 0 10 10 20 0 40 2 0 ARC 8 0 10 20 20 0 40 2 50 270 51 90 "
                             "0 LWPOLYLINE 8 0 90 2 70 1 38 1 10 30 20 0 42 1 10 34 20 0 42 0 0 TEXT 8 0 1 Hello",
                             "0 SECTION 2 TABLES 0 TABLE 2 LAYER 0 LAYER 2 Walls 70 0 62 1 0 LAYER 2 Off 70 0 62 -3 0 ENDTAB 0 ENDSEC ", {1000, true, false, false});
    const Mesh& mesh = model.root().mesh;
    EXPECT_EQ(mesh.faces.size(), 0U);
    // The short line divides the long one.
    std::size_t walls = 0;
    Id layer = NONE;
    for (const Id l : model.layers.ids())
        if (model.layers[l].name == "Walls")
            layer = l;
    ASSERT_NE(layer, NONE);
    EXPECT_EQ(model.layers[layer].color, (Color{255, 0, 0, 255}));
    for (const Id l : model.layers.ids())
        EXPECT_EQ(model.layers[l].visible, model.layers[l].name != "Off");
    for (const Id e : mesh.edges.ids())
        walls += mesh.edges[e].layer == layer ? 1 : 0;
    EXPECT_EQ(walls, 5U);
    EXPECT_EQ(curvesOf(mesh, Curve::Kind::Circle), 1U);
    EXPECT_EQ(curvesOf(mesh, Curve::Kind::Arc), 2U);
    EXPECT_NEAR(mesh.bounds().high.x, 34000, 1e-6);
    // The arc leads from below over the right side; the bulge of the polyline goes below its line, too.
    EXPECT_NE(mesh.findVertex({22000, 0, 0}), NONE);
    EXPECT_EQ(mesh.findVertex({18000, 0, 0}), NONE);
    EXPECT_NE(mesh.findVertex({32000, -2000, 1000}), NONE);
}

TEST(Dxf, ClosedLinesAreFilledIfOneLikes)
{
    const std::string square = "0 POLYLINE 8 0 66 1 70 1 0 VERTEX 8 0 10 0 20 0 0 VERTEX 8 0 10 5 20 0 0 VERTEX 8 0 10 5 20 5 0 VERTEX 8 0 10 0 20 5 0 SEQEND";
    EXPECT_EQ(read(square).root().mesh.faces.size(), 0U);
    EXPECT_EQ(read(square, {}, {1, true, true, false}).root().mesh.faces.size(), 1U);
}

TEST(Dxf, LinesWithAHeightAreWalls)
{
    const Model model = read("0 LINE 8 0 39 3 10 0 20 0 11 4 21 0 0 CIRCLE 8 0 39 3 10 20 20 0 40 1");
    const Mesh& mesh = model.root().mesh;
    EXPECT_EQ(mesh.faces.size(), 49U);
    EXPECT_NEAR(mesh.bounds().high.z, 3, 1e-9);
    std::size_t soft = 0;
    for (const Id e : mesh.edges.ids())
        soft += mesh.edges[e].soft ? 1 : 0;
    EXPECT_EQ(soft, 48U);
}

TEST(Dxf, FacesInPiecesBecomeOne)
{
    const std::string two = "0 3DFACE 8 0 62 1 10 0 20 0 30 0 11 40 21 0 31 0 12 40 22 30 32 0 13 40 23 30 33 0 0 3DFACE 8 0 62 1 10 0 20 0 30 0 11 40 21 30 31 0 12 0 22 30 32 0 13 0 23 30 33 0";
    const Model model = read(two);
    ASSERT_EQ(model.root().mesh.faces.size(), 1U);
    const Face& face = model.root().mesh.faces[*model.root().mesh.faces.ids().begin()];
    EXPECT_NEAR(model.root().mesh.area(*model.root().mesh.faces.ids().begin()), 1200, 1e-9);
    ASSERT_NE(face.look.front, NONE);
    EXPECT_EQ(model.materials[face.look.front].color, (Color{255, 0, 0, 255}));
    EXPECT_EQ(read(two, {}, {1, false, false, false}).root().mesh.faces.size(), 2U);
}

TEST(Dxf, NetsAndBodiesOfFaces)
{
    // A polyface cube and a net of 3 times 2 points.
    std::string cube = "0 POLYLINE 8 0 66 1 70 64 71 8 72 6";
    for (int i = 0; i < 8; ++i)
        cube += " 0 VERTEX 8 0 70 192 10 " + std::to_string(i % 2 * 10) + " 20 " + std::to_string(i / 2 % 2 * 10) + " 30 " + std::to_string(i / 4 * 10);
    for (const char* const f : {"1 3 4 2", "5 6 8 7", "1 2 6 5", "3 7 8 4", "1 5 7 3", "2 4 8 6"})
    {
        const std::string four(f);
        cube += std::string(" 0 VERTEX 8 0 70 128 71 ") + four[0] + " 72 " + four[2] + " 73 " + four[4] + " 74 " + four[6];
    }
    const Mesh body = read(cube + " 0 SEQEND").root().mesh;
    EXPECT_TRUE(body.isSolid());
    EXPECT_NEAR(body.volume(), 1000, 1e-6);
    std::string net = "0 POLYLINE 8 0 66 1 70 16 71 3 72 2";
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 2; ++k)
            net += " 0 VERTEX 8 0 70 64 10 " + std::to_string(i * 10) + " 20 " + std::to_string(k * 10) + " 30 " + std::to_string(i * i);
    EXPECT_EQ(read(net + " 0 SEQEND").root().mesh.faces.size(), 2U);
}

TEST(Dxf, BlocksBecomeComponents)
{
    const std::string blocks = "0 SECTION 2 BLOCKS 0 BLOCK 8 0 2 Okno_\\U+017Elut\u00e9 70 0 10 1 20 1 30 0 0 LINE 8 0 10 1 20 1 11 2 21 1 0 ENDBLK 8 0 "
                               "0 BLOCK 8 0 2 *U1 70 1 10 0 20 0 0 INSERT 8 0 2 Okno_\\U+017Elut\u00e9 10 5 20 0 0 ENDBLK 0 ENDSEC ";
    const Model model = read("0 INSERT 8 0 2 Okno_\\U+017Elut\u00e9 10 100 20 0 41 2 42 2 43 2 50 90 62 1 0 INSERT 8 0 2 *U1 10 0 20 0 70 3 71 2 44 10 45 20 0 INSERT 8 0 2 Nobody 10 0 20 0", blocks);
    ASSERT_EQ(model.root().instances.size(), 7U);
    const Instance& first = model.root().instances[*model.root().instances.ids().begin()];
    const Definition& window = model.definition(first.definition);
    EXPECT_EQ(window.kind, Definition::Kind::Component);
    EXPECT_EQ(window.name, "Okno \u017elut\u00e9");
    ASSERT_NE(first.material, NONE);
    EXPECT_NEAR(distance(first.at.point({1, 0, 0}), {100, 2, 0}), 0, 1e-9);
    EXPECT_NEAR(model.bounds().high.x, 100, 1e-9);
    EXPECT_NEAR(sums(model).second, 2 + 6, 1e-9);
    EXPECT_THROW(read("0 INSERT 8 0 2 A 10 0 20 0", "0 SECTION 2 BLOCKS 0 BLOCK 2 A 10 0 20 0 0 INSERT 2 A 10 1 20 0 0 ENDBLK 0 ENDSEC "), std::runtime_error);
}

TEST(Dxf, AViewAlongAnotherAxis)
{
    // Turned over, x goes to the left.
    const Mesh mesh = read("0 CIRCLE 8 0 10 5 20 0 30 0 40 1 210 0 220 0 230 -1").root().mesh;
    EXPECT_NEAR(mesh.bounds().low.x, -6, 1e-9);
    const Mesh upright = read("0 CIRCLE 8 0 10 5 20 7 30 0 40 1 210 1 220 0 230 0").root().mesh;
    EXPECT_NEAR(upright.bounds().high.y, 6, 1e-9);
    EXPECT_NEAR(upright.bounds().high.z, 8, 1e-9);
}

TEST(Dxf, SplinesAndEllipses)
{
    // A quarter of a circle as a rational curve of the second degree.
    const Mesh quarter = read("0 SPLINE 8 0 70 4 71 2 72 6 73 3 40 0 40 0 40 0 40 1 40 1 40 1 41 1 41 0.70710678118654752 41 1 10 100 20 0 30 0 10 100 20 100 30 0 10 0 20 100 30 0").root().mesh;
    ASSERT_EQ(quarter.edges.size(), 8U);
    for (const Id v : quarter.vertices.ids())
        EXPECT_NEAR(length(quarter.position(v)), 100, 1e-9);
    const Mesh oval = read("0 ELLIPSE 8 0 10 0 20 0 30 0 11 0 21 10 31 0 40 0.5 41 0 42 6.283185307179586").root().mesh;
    EXPECT_NEAR(oval.bounds().high.y, 10, 1e-9);
    EXPECT_NEAR(oval.bounds().high.x, 5, 1e-9);
}

TEST(Dxf, MapsAreBroughtToTheOrigin)
{
    const std::string far = "0 LINE 8 0 10 -740000 20 -1040000 11 -739990 21 -1040000 0 LINE 8 0 10 -740000 20 -1040000 11 -740000 21 -1039995";
    const Box box = read(far, {}, {1000, true, false, false}).root().mesh.bounds();
    EXPECT_NEAR(length(box.low), 0, 1e-6);
    EXPECT_NEAR(box.high.x, 10000, 1e-6);
    EXPECT_THROW(read(far, {}, {1000, true, false, true}), std::runtime_error);
    EXPECT_NEAR(read(far, {}, {1, true, false, true}).root().mesh.bounds().low.x, -740000, 1e-6);
}

TEST(Dxf, UnitsAndForeignFiles)
{
    EXPECT_EQ(imports::unitOfDxf(bytes("0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n 70\n     6\n0\nENDSEC\n")), 1000);
    EXPECT_FALSE(imports::unitOfDxf(bytes("0\nSECTION\n2\nHEADER\n9\n$INSUNITS\n 70\n     0\n0\nENDSEC\n")));
    for (const std::string text : {"", "AutoCAD Binary DXF\r\n\x1a", "AC1015", "nonsense\nmore\n", "0\nEOF\n"})
        EXPECT_THROW((void)imports::fromDxf(bytes(text), {}), std::runtime_error);
}

TEST(Dxf, OurOwnFilesComeBack)
{
    // A pipe with a hole through a wall, a component used three times, one of them mirrored, one skewed; layers, paint.
    Hand hand;
    hand.box(4000, 3000, 2000);
    Document& document = hand.editor.document;
    Model model = document.model();
    Definition root = model.root();
    const std::vector<Vec3> ring = [] {
        std::vector<Vec3> all;
        for (int i = 0; i < 24; ++i)
            all.push_back({2000 + 500 * std::cos(i * std::numbers::pi / 12), 1000 + 500 * std::sin(i * std::numbers::pi / 12), 2000});
        return all;
    }();
    const auto inner = root.mesh.addPath(ring, true, {});
    ASSERT_FALSE(inner.faces.empty());
    Layer paper;
    paper.name = "Pap\u00edr & co.";
    paper.color = {0, 255, 0, 255};
    const Id layer = model.layers.add(paper);
    Material red;
    red.name = "Red";
    red.color = {255, 0, 0, 255};
    const Id paint = model.materials.add(red);
    for (const Id f : inner.faces)
        if (root.mesh.area(f) < 1e6)
        {
            root.mesh.faces[f].look.front = root.mesh.faces[f].look.back = paint;
            const Id top = root.mesh.pushPull(f, 700);
            ASSERT_NE(top, NONE);
        }
    for (const Id e : root.mesh.edges.ids())
        if (const auto [a, b] = root.mesh.ends(e); std::abs(std::abs(a.z - b.z) - 700) < 1e-6)
            root.mesh.edges[e].soft = root.mesh.edges[e].smooth = true;
    Definition part;
    part.kind = Definition::Kind::Component;
    part.name = "Part";
    part.mesh.addPath({{0, 0, 0}, {300, 0, 0}, {300, 200, 100}, {0, 200, 100}}, true);
    const Id made = model.definitions.add(std::make_shared<const Definition>(std::move(part)));
    Instance one;
    one.definition = made;
    one.layer = layer;
    one.material = paint;
    one.at = Transform::translation({5000, 100, 50}) * Transform::rotation({}, normalized(Vec3{1, 2, 3}), 1.1) * Transform::scaling({}, {2, 1, 0.5});
    root.instances.add(one);
    one.at = Transform::translation({-5000, 100, 50}) * Transform::rotation({}, normalized(Vec3{3, -2, 1}), 2.5) * Transform::scaling({}, {1, 1, -1});
    root.instances.add(one);
    one.at = {{1, 0, 0}, {0.5, 1, 0}, {0, 0, 1}, {0, 9000, 0}};
    root.instances.add(one);
    model.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));

    const auto [area, along] = sums(model);
    for (const bool edges : {true, false})
        for (const double unit : {1.0, 1000.0})
        {
            const auto files = exports::toDxf(model, "x", {unit, true, edges});
            ASSERT_EQ(files.size(), 1U);
            EXPECT_EQ(imports::unitOfDxf(files[0].data), unit);
            const auto back = imports::fromDxf(files[0].data, {unit, true, false, false});
            const auto [area2, along2] = sums(back.model);
            const double near = unit == 1 ? 1e-6 : 1e-4;
            EXPECT_NEAR(area2 / area, 1, near);
            EXPECT_NEAR(along2 / along, 1, near) << edges;
            EXPECT_EQ(back.model.root().instances.size(), 2U) << "the skewed one is loose";
            const Box a = model.bounds(), b = back.model.bounds();
            EXPECT_NEAR(distance(a.low, b.low) + distance(a.high, b.high), 0, 0.1);
            const Instance& first = back.model.root().instances[*back.model.root().instances.ids().begin()];
            EXPECT_EQ(back.model.definition(first.definition).name, "Part");
            EXPECT_NE(first.material, NONE);
            EXPECT_EQ(back.model.layers[first.layer].color, (Color{0, 255, 0, 255}));
        }
    const auto lines = imports::fromDxf(exports::toDxf(model, "x", {1, false, true})[0].data, {});
    EXPECT_EQ(lines.faces, 0U);
    EXPECT_NEAR(sums(lines.model).second / along, 1, 1e-6);
}

TEST(Dxf, DamagedFilesAreRefused)
{
    Hand hand;
    hand.box(4000, 3000, 2000);
    const Bytes whole = exports::toDxf(hand.editor.document.model(), "x")[0].data;
    unsigned seed = 5;
    for (std::size_t i = 0; i < 600; ++i)
    {
        Bytes broken = whole;
        if (i % 3 == 0)
            broken.resize(whole.size() * i / 600);
        else
            for (int k = 0; k < 4; ++k)
            {
                seed = seed * 1103515245U + 12345U;
                broken[(seed >> 8) % broken.size()] = static_cast<std::uint8_t>(i % 3 == 1 ? '0' + (seed >> 24) % 10 : (seed >> 24) % 128);
            }
        try
        {
            const auto read = imports::fromDxf(broken, {1, true, i % 2 == 0, false});
            EXPECT_TRUE(read.model.root().mesh.problems().empty());
        }
        catch (const std::runtime_error&)
        {
        }
    }
}
