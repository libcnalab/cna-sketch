// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <random>

#include "core/Mesh.hpp"

using namespace sketch;

namespace
{
    void expectSound(const Mesh& mesh)
    {
        for (const auto& problem : mesh.problems())
            ADD_FAILURE() << problem;
    }
    std::vector<Vec3> rectangle(double x, double y, double w, double h, double z = 0) { return {{x, y, z}, {x + w, y, z}, {x + w, y + h, z}, {x, y + h, z}}; }
    Mesh::Change draw(Mesh& mesh, const std::vector<Vec3>& loop) { return mesh.addPath(loop, true, {}); }
    Id faceAt(const Mesh& mesh, Vec3 p, Vec3 normal = {})
    {
        for (const Id f : mesh.faces.ids())
            if (mesh.faces[f].plane.contains(p) && (normal == Vec3{} || dot(mesh.faces[f].plane.normal, normal) > 0.99) && mesh.faceContains(f, p))
                return f;
        return NONE;
    }
    Mesh box(double w, double d, double h)
    {
        Mesh mesh;
        const auto made = draw(mesh, rectangle(0, 0, w, d));
        mesh.pushPull(made.faces.at(0), -h); // the front of a face on the ground is below
        return mesh;
    }
    double totalArea(const Mesh& mesh)
    {
        double sum = 0;
        for (const Id f : mesh.faces.ids())
            sum += mesh.area(f);
        return sum;
    }
}

TEST(Mesh, ClosingAFlatLoopMakesAFace)
{
    Mesh mesh;
    mesh.addPath({{0, 0, 0}, {100, 0, 0}});
    mesh.addPath({{100, 0, 0}, {100, 50, 0}});
    mesh.addPath({{100, 50, 0}, {0, 50, 0}});
    EXPECT_EQ(mesh.faces.size(), 0U);
    mesh.addPath({{0, 50, 0}, {0, 0, 0}});
    ASSERT_EQ(mesh.faces.size(), 1U);
    const Id f = *mesh.faces.ids().begin();
    EXPECT_NEAR(mesh.area(f), 5000, 1e-9);
    EXPECT_LT(mesh.faces[f].plane.normal.z, 0) << "the front of a face on the ground is below";
    expectSound(mesh);
}

TEST(Mesh, ALoopThatIsNotFlatGetsNoFace)
{
    Mesh mesh;
    mesh.addPath({{0, 0, 0}, {100, 0, 0}, {100, 100, 30}, {0, 100, 0}}, true);
    EXPECT_EQ(mesh.faces.size(), 0U);
    mesh.addPath({{0, 0, 0}, {100, 100, 30}});
    EXPECT_EQ(mesh.faces.size(), 2U) << "a diagonal makes two flat triangles";
    expectSound(mesh);
}

TEST(Mesh, ALineDividesAFace)
{
    Mesh mesh;
    draw(mesh, rectangle(0, 0, 100, 100));
    mesh.addPath({{50, 0, 0}, {50, 100, 0}});
    EXPECT_EQ(mesh.faces.size(), 2U);
    EXPECT_EQ(mesh.edges.size(), 7U);
    EXPECT_NEAR(totalArea(mesh), 10000, 1e-6);
    // A line that ends inside divides nothing.
    mesh.addPath({{0, 50, 0}, {20, 50, 0}});
    EXPECT_EQ(mesh.faces.size(), 2U);
    expectSound(mesh);
}

TEST(Mesh, CrossingLinesSplitEachOther)
{
    Mesh mesh;
    mesh.addPath({{0, 0, 0}, {100, 100, 0}});
    mesh.addPath({{0, 100, 0}, {100, 0, 0}});
    EXPECT_EQ(mesh.edges.size(), 4U);
    EXPECT_EQ(mesh.vertices.size(), 5U);
    // The frame makes four triangles of it.
    draw(mesh, rectangle(0, 0, 100, 100));
    EXPECT_EQ(mesh.faces.size(), 4U);
    expectSound(mesh);
}

TEST(Mesh, OverlappingLinesAreOne)
{
    Mesh mesh;
    mesh.addPath({{0, 0, 0}, {100, 0, 0}});
    mesh.addPath({{50, 0, 0}, {150, 0, 0}});
    EXPECT_EQ(mesh.edges.size(), 3U);
    mesh.addPath({{-10, 0, 0}, {200, 0, 0}});
    EXPECT_EQ(mesh.edges.size(), 5U);
    expectSound(mesh);
}

TEST(Mesh, ALoopInsideAFaceMakesAHole)
{
    Mesh mesh;
    draw(mesh, rectangle(0, 0, 100, 100));
    draw(mesh, rectangle(20, 20, 30, 30));
    ASSERT_EQ(mesh.faces.size(), 2U);
    const Id around = faceAt(mesh, {5, 5, 0}), inner = faceAt(mesh, {30, 30, 0});
    ASSERT_NE(around, inner);
    EXPECT_EQ(mesh.faces[around].holes.size(), 1U);
    EXPECT_NEAR(mesh.area(around), 9100, 1e-6);
    // Without the inner face the hole is open.
    mesh.erase({}, {inner});
    EXPECT_EQ(mesh.faces.size(), 1U);
    EXPECT_EQ(mesh.edges.size(), 8U);
    // Without the border of the hole the face closes again.
    mesh.erase({mesh.loopEdges(mesh.faces[around].holes[0])[0]}, {});
    ASSERT_EQ(mesh.faces.size(), 1U);
    EXPECT_NEAR(totalArea(mesh), 10000, 1e-6);
    expectSound(mesh);
}

TEST(Mesh, ALoopAroundAFaceMakesARing)
{
    Mesh mesh;
    draw(mesh, rectangle(20, 20, 30, 30));
    draw(mesh, rectangle(0, 0, 100, 100));
    EXPECT_EQ(mesh.faces.size(), 2U);
    EXPECT_NEAR(totalArea(mesh), 10000, 1e-6);
    expectSound(mesh);
}

TEST(Mesh, ErasingTheEdgeBetweenTwoPiecesJoinsThem)
{
    Mesh mesh;
    draw(mesh, rectangle(0, 0, 100, 100));
    mesh.addPath({{50, 0, 0}, {50, 100, 0}});
    const auto middle = mesh.findEdge(mesh.findVertex({50, 0, 0}), mesh.findVertex({50, 100, 0}));
    mesh.erase({middle}, {});
    EXPECT_EQ(mesh.faces.size(), 1U);
    EXPECT_EQ(mesh.edges.size(), 4U) << "the divided sides are whole again";
    EXPECT_EQ(mesh.vertices.size(), 4U);
    // An edge of the border takes the face with it, and drawing it again brings the face back.
    mesh.erase({*mesh.edges.ids().begin()}, {});
    EXPECT_EQ(mesh.faces.size(), 0U);
    EXPECT_EQ(mesh.edges.size(), 3U);
    draw(mesh, rectangle(0, 0, 100, 100));
    EXPECT_EQ(mesh.faces.size(), 1U);
    expectSound(mesh);
}

TEST(Mesh, PullingAFaceMakesABox)
{
    const Mesh mesh = box(100, 50, 30);
    EXPECT_EQ(mesh.faces.size(), 6U);
    EXPECT_EQ(mesh.edges.size(), 12U);
    EXPECT_EQ(mesh.vertices.size(), 8U);
    EXPECT_TRUE(mesh.isSolid());
    EXPECT_NEAR(mesh.volume(), 150000, 1e-6);
    // Every front is outside.
    const Vec3 middle{50, 25, 15};
    for (const Id f : mesh.faces.ids())
        EXPECT_GT(mesh.faces[f].plane.distance(middle) * -1, 0);
    expectSound(mesh);
}

TEST(Mesh, PullingTheTopStretchesTheSides)
{
    Mesh mesh = box(100, 50, 30);
    const Id top = mesh.pushPull(faceAt(mesh, {50, 25, 30}), 20);
    EXPECT_NEAR(mesh.faces[top].plane.offset, 50, 1e-9);
    EXPECT_EQ(mesh.faces.size(), 6U);
    EXPECT_EQ(mesh.edges.size(), 12U);
    EXPECT_NEAR(mesh.volume(), 250000, 1e-6);
    mesh.pushPull(top, -40);
    EXPECT_EQ(mesh.faces.size(), 6U);
    EXPECT_EQ(mesh.edges.size(), 12U);
    EXPECT_EQ(mesh.vertices.size(), 8U);
    EXPECT_NEAR(mesh.volume(), 50000, 1e-6);
    expectSound(mesh);
}

TEST(Mesh, PullingAPieceOfTheTop)
{
    Mesh mesh = box(100, 50, 30);
    mesh.addPath({{40, 0, 30}, {40, 50, 30}});
    EXPECT_EQ(mesh.faces.size(), 7U);
    const Id high = mesh.pushPull(faceAt(mesh, {20, 25, 30}), 20);
    EXPECT_EQ(mesh.faces.size(), 8U) << "a step: both sides are one face each";
    EXPECT_NEAR(mesh.volume(), 100 * 50 * 30 + 40 * 50 * 20, 1e-6);
    EXPECT_TRUE(mesh.isSolid());
    expectSound(mesh);
    // Back down, flush with the rest: only the line stays.
    mesh.pushPull(high, -20);
    EXPECT_EQ(mesh.faces.size(), 7U);
    EXPECT_NEAR(mesh.volume(), 150000, 1e-6);
    expectSound(mesh);
}

TEST(Mesh, PushingStopsAtTheFirstFaceInTheWay)
{
    const auto edgeAt = [](const Mesh& mesh, Vec3 a, Vec3 b) {
        for (const Id e : mesh.edges.ids())
            if (distance(lerp(mesh.position(mesh.edges[e].a), mesh.position(mesh.edges[e].b), 0.5), lerp(a, b, 0.5)) < 1e-6)
                return e;
        return NONE;
    };
    for (const double by : {30.0, -30.0}) // the upper edge of the left side goes in or out
    {
        Mesh mesh = box(100, 80, 50);
        const Id edge = edgeAt(mesh, {0, 0, 50}, {0, 80, 50});
        ASSERT_NE(edge, NONE);
        std::map<Id, Vec3> to;
        for (const Id v : {mesh.edges[edge].a, mesh.edges[edge].b})
            to[v] = mesh.position(v) + Vec3{by, 0, 0};
        mesh.moveVertices(to);
        expectSound(mesh);
        const auto limit = mesh.pushLimit(faceAt(mesh, {100, 40, 25}));
        ASSERT_TRUE(limit);
        EXPECT_NEAR(*limit, by > 0 ? 70 : 100, 1e-9);
        const auto slope = mesh.pushLimit(faceAt(mesh, {by / 2, 40, 25}));
        ASSERT_TRUE(slope);
        EXPECT_EQ(*slope, 0) << "one of the faces next to it goes back below it";
        mesh.pushPull(faceAt(mesh, {100, 40, 25}), -*limit);
        EXPECT_NEAR(mesh.volume(), 30 * 50 / 2 * 80, 1e-6);
        EXPECT_EQ(mesh.faces.size(), 5U);
        EXPECT_TRUE(mesh.isSolid());
        expectSound(mesh);
    }
}

TEST(Mesh, PushingAPocketAndThroughTheBody)
{
    Mesh mesh = box(100, 100, 30);
    draw(mesh, rectangle(30, 30, 20, 20, 30));
    const Id piece = faceAt(mesh, {40, 40, 30});
    const auto limit = mesh.pushLimit(piece);
    ASSERT_TRUE(limit);
    EXPECT_NEAR(*limit, 30, 1e-9);
    Mesh pocket = mesh;
    const Id floor = pocket.pushPull(piece, -10);
    EXPECT_GT(pocket.faces[floor].plane.normal.z, 0);
    EXPECT_EQ(pocket.faces.size(), 11U);
    EXPECT_NEAR(pocket.volume(), 300000 - 4000, 1e-6);
    EXPECT_TRUE(pocket.isSolid());
    expectSound(pocket);
    // As deep as the body: a hole through it.
    EXPECT_EQ(mesh.pushPull(piece, -30), NONE);
    EXPECT_EQ(mesh.faces.size(), 10U);
    EXPECT_NEAR(mesh.volume(), 300000 - 12000, 1e-6);
    EXPECT_TRUE(mesh.isSolid());
    const Id bottom = faceAt(mesh, {5, 5, 0});
    EXPECT_EQ(mesh.faces[bottom].holes.size(), 1U);
    expectSound(mesh);
}

TEST(Mesh, PushingACornerAway)
{
    Mesh mesh = box(100, 100, 30);
    mesh.addPath({{60, 100, 30}, {60, 60, 30}, {100, 60, 30}});
    mesh.pushPull(faceAt(mesh, {80, 80, 30}), -10);
    EXPECT_TRUE(mesh.isSolid());
    EXPECT_NEAR(mesh.volume(), 300000 - 16000, 1e-6);
    EXPECT_EQ(mesh.faces.size(), 9U);
    expectSound(mesh);
    Mesh all = box(100, 100, 30);
    all.addPath({{60, 100, 30}, {60, 60, 30}, {100, 60, 30}});
    all.pushPull(faceAt(all, {80, 80, 30}), -30);
    EXPECT_TRUE(all.isSolid());
    EXPECT_EQ(all.faces.size(), 8U) << "an L";
    EXPECT_NEAR(all.volume(), 300000 - 48000, 1e-6);
    expectSound(all);
}

TEST(Mesh, PullingBesideABodyKeepsItsWall)
{
    Mesh mesh = box(100, 100, 30);
    draw(mesh, rectangle(100, 0, 50, 100));
    const Id beside = faceAt(mesh, {125, 50, 0});
    mesh.pushPull(beside, -30);
    EXPECT_NE(faceAt(mesh, {100, 50, 15}, X_AXIS), NONE) << "the wall between the two is still there";
    expectSound(mesh);
}

TEST(Mesh, PullingWithAHole)
{
    Mesh mesh;
    draw(mesh, rectangle(0, 0, 100, 100));
    draw(mesh, rectangle(20, 20, 30, 30));
    mesh.erase({}, {faceAt(mesh, {30, 30, 0})});
    mesh.pushPull(faceAt(mesh, {5, 5, 0}), -50);
    EXPECT_TRUE(mesh.isSolid());
    EXPECT_EQ(mesh.faces.size(), 10U);
    EXPECT_NEAR(mesh.volume(), 9100 * 50, 1e-6);
    expectSound(mesh);
}

TEST(Mesh, KeepingTheStart)
{
    Mesh mesh = box(100, 50, 30);
    mesh.pushPull(faceAt(mesh, {50, 25, 30}), 20, true);
    EXPECT_NE(faceAt(mesh, {50, 25, 30}), NONE);
    EXPECT_NE(faceAt(mesh, {50, 25, 50}), NONE);
    EXPECT_EQ(mesh.edges.size(), 20U);
    EXPECT_EQ(mesh.faces.size(), 11U);
    expectSound(mesh);
}

TEST(Mesh, ACylinderHasSoftSides)
{
    Mesh mesh;
    std::vector<Vec3> circle;
    for (int i = 0; i < 24; ++i)
        circle.push_back({50 * std::cos(i * std::numbers::pi / 12), 50 * std::sin(i * std::numbers::pi / 12), 0});
    Mesh::Drawing drawing;
    drawing.curve = mesh.curves.add({Curve::Kind::Circle, {}, Z_AXIS, 50, 24});
    mesh.addPath(circle, true, drawing);
    mesh.pushPull(*mesh.faces.ids().begin(), -80);
    EXPECT_EQ(mesh.faces.size(), 26U);
    EXPECT_TRUE(mesh.isSolid());
    int soft = 0;
    for (const Id e : mesh.edges.ids())
        soft += mesh.edges[e].soft && mesh.edges[e].smooth ? 1 : 0;
    EXPECT_EQ(soft, 24);
    EXPECT_EQ(mesh.curves.size(), 2U);
    // Longer: the sides grow, their edges stay soft.
    mesh.pushPull(faceAt(mesh, {0, 0, 80}), 20);
    EXPECT_EQ(mesh.faces.size(), 26U);
    EXPECT_EQ(mesh.edges.size(), 72U);
    expectSound(mesh);
}

TEST(Mesh, MovingAVertexFoldsFaces)
{
    Mesh mesh = box(100, 100, 100);
    mesh.moveVertices({{mesh.findVertex({100, 100, 100}), {100, 100, 150}}});
    EXPECT_EQ(mesh.faces.size(), 7U) << "the top is two triangles, the two sides stay flat";
    EXPECT_TRUE(mesh.isSolid());
    expectSound(mesh);
    // Moving a whole side stretches the box.
    Mesh other = box(100, 100, 100);
    std::map<Id, Vec3> to;
    for (const Id v : other.vertices.ids())
        if (other.position(v).x > 50)
            to[v] = other.position(v) + Vec3{30, 0, 0};
    other.moveVertices(to);
    EXPECT_EQ(other.faces.size(), 6U);
    EXPECT_NEAR(other.volume(), 1.3e6, 1e-3);
    expectSound(other);
}

TEST(Mesh, MovingAnEdgeOntoAnotherMakesAPrism)
{
    Mesh mesh = box(100, 100, 100);
    std::map<Id, Vec3> to;
    for (const double y : {0.0, 100.0})
        to[mesh.findVertex({100, y, 100})] = {0, y, 100};
    mesh.moveVertices(to);
    EXPECT_EQ(mesh.faces.size(), 5U);
    EXPECT_TRUE(mesh.isSolid());
    EXPECT_NEAR(mesh.volume(), 5e5, 1e-3);
    expectSound(mesh);
}

TEST(Mesh, WhatIsInsertedIsJoinedOnlyWhereItTouches)
{
    // Hilly ground of 12 x 12 fields, each of two triangles.
    Mesh ground;
    const auto at = [](int x, int y) { return Vec3{x * 100.0, y * 100.0, x < 6 ? 0 : 7.0 * ((x * 5 + y * 3) % 11)}; };
    for (int x = 0; x < 12; ++x)
        for (int y = 0; y < 12; ++y)
            for (const auto& corners : {std::vector<Vec3>{at(x, y), at(x + 1, y), at(x + 1, y + 1)}, std::vector<Vec3>{at(x, y), at(x + 1, y + 1), at(x, y + 1)}})
                ground.addPath(corners, true, {});
    ASSERT_TRUE(ground.problems().empty());
    ASSERT_EQ(ground.faces.size(), 288U);
    const auto edges = ground.edges.size();

    // Beside everything it comes as it is.
    Mesh mesh;
    mesh.addPath(std::vector<Vec3>{{150, 110, 0}, {180, 110, 0}, {180, 130, 0}, {150, 130, 0}}, true, {});
    Mesh apart = mesh;
    const auto beside = apart.insert(ground, Transform::translation({5000, 0, 0}));
    EXPECT_EQ(beside.faces.size(), 288U);
    EXPECT_EQ(beside.edges.size(), edges);
    EXPECT_EQ(apart.faces.size(), 289U);
    EXPECT_TRUE(apart.problems().empty());

    // The rectangle lies in one of the triangles and cuts a hole into it.
    const auto around = mesh.insert(ground, {});
    EXPECT_TRUE(mesh.problems().empty());
    EXPECT_EQ(mesh.faces.size(), 289U);
    EXPECT_EQ(mesh.edges.size(), edges + 4);
    EXPECT_EQ(around.edges.size(), edges);
    double area = 0;
    int holes = 0;
    for (const Id f : mesh.faces.ids())
    {
        area += mesh.area(f);
        holes += static_cast<int>(mesh.faces[f].holes.size());
    }
    double before = 0;
    for (const Id f : ground.faces.ids())
        before += ground.area(f);
    EXPECT_NEAR(area, before, 1e-3);
    EXPECT_EQ(holes, 1);

    // Once more at the same place nothing is added.
    mesh.insert(ground, {});
    EXPECT_TRUE(mesh.problems().empty());
    EXPECT_EQ(mesh.edges.size(), edges + 4);
    EXPECT_EQ(mesh.faces.size(), 289U);
}

TEST(Mesh, InsertedGeometrySticks)
{
    Mesh mesh = box(100, 100, 30), other;
    draw(other, rectangle(0, 0, 20, 20));
    mesh.insert(other, Transform::translation({40, 40, 30}));
    EXPECT_EQ(mesh.faces.size(), 7U);
    const Id around = faceAt(mesh, {5, 5, 30});
    EXPECT_EQ(mesh.faces[around].holes.size(), 1U);
    expectSound(mesh);
    // Mirrored, the fronts are outside all the same.
    Mesh mirrored;
    mirrored.insert(box(10, 20, 30), Transform::scaling({}, {-1, 1, 1}));
    for (const Id f : mirrored.faces.ids())
        EXPECT_LT(mirrored.faces[f].plane.distance({-5, 10, 15}), 0);
    expectSound(mirrored);
    const Mesh part = mesh.extract({}, {around});
    EXPECT_EQ(part.faces.size(), 1U);
    EXPECT_EQ(part.edges.size(), 8U);
    expectSound(part);
}

TEST(Mesh, WhatHangsTogether)
{
    Mesh mesh = box(10, 10, 10);
    mesh.insert(box(10, 10, 10), Transform::translation({50, 0, 0}));
    std::set<Id> edges{*mesh.edges.ids().begin()}, faces;
    mesh.connected(edges, faces);
    EXPECT_EQ(edges.size(), 12U);
    EXPECT_EQ(faces.size(), 6U);
    EXPECT_NEAR(mesh.volume(), 2000, 1e-9);
}

/// Draws, pulls, pushes and erases at random on a grid, where everything meets everything all the time.
TEST(Mesh, StaysSoundWhateverIsDone)
{
    for (unsigned seed = 1; seed <= 60; ++seed)
    {
        std::mt19937 random(seed);
        const auto number = [&](int low, int high) { return std::uniform_int_distribution<int>(low, high)(random); };
        Mesh mesh = box(100, 100, 50);
        for (int step = 0; step < 40; ++step)
        {
            std::string what;
            const std::vector<Id> faces = mesh.faces.ids().list();
            const int choice = number(0, 9);
            if (choice <= 3 && !faces.empty())
            {
                // A rectangle on a face, on a grid of 10 mm.
                const Id f = faces[static_cast<std::size_t>(number(0, static_cast<int>(faces.size()) - 1))];
                const PlaneFrame frame(mesh.faces[f].plane);
                const Vec2 corner = frame.to2D(mesh.position(mesh.faces[f].outer[0]));
                const Vec2 at{corner.x + 10 * number(-4, 4), corner.y + 10 * number(-4, 4)};
                const double w = 10 * number(1, 6), h = 10 * number(1, 6);
                draw(mesh, {frame.to3D(at), frame.to3D({at.x + w, at.y}), frame.to3D({at.x + w, at.y + h}), frame.to3D({at.x, at.y + h})});
                what = "rectangle";
            }
            else if (choice <= 7 && !faces.empty())
            {
                const Id f = faces[static_cast<std::size_t>(number(0, static_cast<int>(faces.size()) - 1))];
                double by = 10 * number(-4, 4);
                if (const auto limit = mesh.pushLimit(f); limit && by < -*limit)
                    by = -*limit;
                mesh.pushPull(f, by, number(0, 9) == 0);
                what = "push " + std::to_string(by);
            }
            else if (!mesh.edges.empty())
            {
                const std::vector<Id> edges = mesh.edges.ids().list();
                mesh.erase({edges[static_cast<std::size_t>(number(0, static_cast<int>(edges.size()) - 1))]}, {});
                what = "erase";
            }
            if (const auto problems = mesh.problems(); !problems.empty())
            {
                ADD_FAILURE() << "seed " << seed << ", step " << step << ", " << what << ": " << problems[0];
                break;
            }
        }
    }
}
