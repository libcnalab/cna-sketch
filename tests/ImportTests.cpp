// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <chrono>

#include "Hand.hpp"
#include "core/Commands.hpp"
#include "core/Export.hpp"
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
    const auto start = std::chrono::steady_clock::now();
    const auto all = read(text);
    EXPECT_GT(all.faces, 5000U);
    EXPECT_LT(all.faces, 45000U);
    EXPECT_NEAR(all.model.root().mesh.bounds().high.x, N * 100.0, 1e-6);
    EXPECT_LT(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), 20);
}
