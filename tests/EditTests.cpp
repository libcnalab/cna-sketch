// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <numbers>
#include <random>

#include "core/Edit.hpp"
#include "core/Offset.hpp"

using namespace sketch;

namespace
{
    void expectSound(const Mesh& mesh)
    {
        for (const auto& problem : mesh.problems())
            ADD_FAILURE() << problem;
    }
    std::vector<Vec3> rectangle(double x, double y, double w, double h, double z = 0) { return {{x, y, z}, {x + w, y, z}, {x + w, y + h, z}, {x, y + h, z}}; }
    Id faceAt(const Mesh& mesh, Vec3 p)
    {
        for (const Id f : mesh.faces.ids())
            if (mesh.faces[f].plane.contains(p) && mesh.faceContains(f, p))
                return f;
        return NONE;
    }
    void addBox(Mesh& mesh, Vec3 at, Vec3 size)
    {
        Mesh box;
        box.pushPull(box.addPath(rectangle(0, 0, size.x, size.y), true, {}).faces.at(0), -size.z);
        mesh.insert(box, Transform::translation(at));
    }
    std::vector<Vec3> circle(Vec3 center, Vec3 u, Vec3 v, double radius, int segments)
    {
        std::vector<Vec3> all;
        for (int i = 0; i < segments; ++i)
            all.push_back(center + u * (radius * std::cos(2 * std::numbers::pi * i / segments)) + v * (radius * std::sin(2 * std::numbers::pi * i / segments)));
        return all;
    }
    double circleArea(double r, int n) { return n / 2.0 * r * r * std::sin(2 * std::numbers::pi / n); }
    Selection everything(const Document& document)
    {
        Selection all;
        const Definition& d = document.activeContent();
        for (const Id e : d.mesh.edges.ids())
            all.insert({Entity::Kind::Edge, e});
        for (const Id f : d.mesh.faces.ids())
            all.insert({Entity::Kind::Face, f});
        for (const Id i : d.instances.ids())
            all.insert({Entity::Kind::Instance, i});
        return all;
    }
}

TEST(Offset, OfASquareIsASquare)
{
    const std::vector<Vec2> square{{0, 0}, {100, 0}, {100, 100}, {0, 100}};
    const auto outside = offsetPath(square, true, 10);
    ASSERT_EQ(outside.size(), 1U);
    EXPECT_NEAR(doubleArea(outside[0].points) / 2, 120 * 120, 1e-6);
    EXPECT_EQ(outside[0].sources, (std::vector<int>{0, 1, 2, 3}));
    const auto inside = offsetPath(square, true, -10);
    ASSERT_EQ(inside.size(), 1U);
    EXPECT_NEAR(doubleArea(inside[0].points) / 2, 80 * 80, 1e-6);
    EXPECT_TRUE(offsetPath(square, true, -51).empty()) << "nothing is left";
    EXPECT_TRUE(offsetPath(square, true, -80).empty()) << "and it does not turn inside out";
}

TEST(Offset, OfANarrowShapeFallsIntoPieces)
{
    // Two rooms with a corridor of 10 between them.
    const std::vector<Vec2> shape{{0, 0}, {100, 0}, {100, 45}, {200, 45}, {200, 0}, {300, 0}, {300, 100}, {200, 100}, {200, 55}, {100, 55}, {100, 100}, {0, 100}};
    const auto one = offsetPath(shape, true, -2);
    ASSERT_EQ(one.size(), 1U);
    const auto two = offsetPath(shape, true, -10);
    ASSERT_EQ(two.size(), 2U);
    for (const auto& loop : two)
        EXPECT_NEAR(doubleArea(loop.points) / 2, 80 * 80, 1e-6);
}

TEST(Offset, OfALineIsBesideIt)
{
    const auto beside = offsetPath({{0, 0}, {100, 0}, {100, 50}}, false, 10);
    ASSERT_EQ(beside.size(), 1U);
    EXPECT_FALSE(beside[0].closed);
    ASSERT_EQ(beside[0].points.size(), 3U);
    EXPECT_NEAR(beside[0].points[1].x, 110, 1e-9);
    EXPECT_NEAR(beside[0].points[1].y, -10, 1e-9);
}

TEST(Offset, OfRandomShapesNeverComesTooNear)
{
    std::mt19937 random(7);
    std::uniform_real_distribution<double> radius(30, 100), by(-60, 60);
    for (int round = 0; round < 300; ++round)
    {
        std::vector<Vec2> star;
        const int n = 3 + round % 11;
        for (int i = 0; i < n; ++i)
        {
            const double r = radius(random), a = 2 * std::numbers::pi * i / n;
            star.push_back({r * std::cos(a), r * std::sin(a)});
        }
        const double d = by(random);
        for (const auto& loop : offsetPath(star, true, d))
        {
            ASSERT_EQ(loop.sources.size(), loop.points.size());
            for (std::size_t i = 0; i < loop.points.size(); ++i)
            {
                const Vec2 a = loop.points[i], b = loop.points[(i + 1) % loop.points.size()], middle = (a + b) * 0.5;
                double nearest = 1e9;
                for (std::size_t k = 0; k < star.size(); ++k)
                    nearest = std::min(nearest, length(star[k] + (star[(k + 1) % star.size()] - star[k]) * nearestOnSegment(star[k], star[(k + 1) % star.size()], middle) - middle));
                ASSERT_GT(nearest, std::abs(d) - 0.02) << "round " << round;
            }
        }
    }
}

TEST(Edit, AMovedCircleStaysOneAndStretchesNothing)
{
    Document document;
    document.begin("Draw");
    const Id c = document.mesh().curves.add({Curve::Kind::Circle, {0, 0, 0}, Z_AXIS, 100, 24});
    Mesh::Drawing drawing;
    drawing.curve = c;
    document.mesh().addPath(circle({}, X_AXIS, Y_AXIS, 100, 24), true, drawing);
    document.commit();
    document.begin("Move");
    transformEntities(document, everything(document), Transform::translation({500, 0, 20}));
    document.commit();
    const Mesh& mesh = document.activeContent().mesh;
    expectSound(mesh);
    ASSERT_TRUE(mesh.curves.has(c));
    EXPECT_EQ(mesh.curves[c].kind, Curve::Kind::Circle);
    EXPECT_TRUE(same(mesh.curves[c].center, {500, 0, 20}));
}

TEST(Edit, AMovedEdgeTakesItsFacesAlong)
{
    Document document;
    document.begin("Draw");
    addBox(document.mesh(), {}, {100, 100, 100});
    document.commit();
    const Mesh box = document.activeContent().mesh;
    const Id ridge = box.findEdge(box.findVertex({0, 0, 100}), box.findVertex({0, 100, 100}));
    ASSERT_NE(ridge, NONE);
    document.begin("Move");
    transformEntities(document, {{Entity::Kind::Edge, ridge}}, Transform::translation({-50, 0, 0}));
    document.commit();
    const Mesh& mesh = document.activeContent().mesh;
    expectSound(mesh);
    EXPECT_TRUE(mesh.isSolid());
    EXPECT_NEAR(mesh.volume(), 1e6 + 0.5 * 50 * 100 * 100, 1);
}

TEST(Edit, CopiesJoinWhatIsThere)
{
    Document document;
    document.begin("Draw");
    document.mesh().addPath(rectangle(0, 0, 1000, 1000), true, {});
    const auto small = document.mesh().addPath(rectangle(0, 0, 100, 100, 300), true, {});
    document.commit();
    Selection chosen = selectionOf(small);
    document.begin("Copy");
    const Selection copy = copyEntities(document, chosen, Transform::translation({200, 200, -300}));
    document.commit();
    const Mesh& mesh = document.activeContent().mesh;
    expectSound(mesh);
    EXPECT_FALSE(copy.empty());
    EXPECT_EQ(mesh.faces.size(), 3U); // the large one with a hole, the piece in it, the one above
    EXPECT_NEAR(mesh.area(faceAt(mesh, {900, 900, 0})), 1e6 - 1e4, 1e-3);
}

TEST(Edit, WhatIsPutDownSticks)
{
    Document document;
    document.begin("Draw");
    document.mesh().addPath(rectangle(0, 0, 1000, 1000), true, {});
    const Selection chosen = selectionOf(document.mesh().addPath(rectangle(0, 0, 100, 100, 300), true, {}));
    document.commit();
    document.begin("Move");
    transformEntities(document, chosen, Transform::translation({200, 200, -300}));
    const Selection now = settle(document, chosen);
    document.commit();
    const Mesh& mesh = document.activeContent().mesh;
    expectSound(mesh);
    EXPECT_EQ(mesh.faces.size(), 2U);
    EXPECT_NEAR(mesh.area(faceAt(mesh, {900, 900, 0})), 1e6 - 1e4, 1e-3);
    int faces = 0;
    for (const Entity& e : now)
        faces += e.kind == Entity::Kind::Face ? 1 : 0;
    EXPECT_EQ(faces, 1);
}

TEST(Edit, AMirroredBodyKeepsItsFrontsOutside)
{
    Document document;
    document.begin("Draw");
    addBox(document.mesh(), {10, 0, 0}, {100, 200, 300});
    document.commit();
    document.begin("Scale");
    transformEntities(document, everything(document), Transform::scaling({}, {-1, 1, 1}));
    document.commit();
    const Mesh& mesh = document.activeContent().mesh;
    expectSound(mesh);
    EXPECT_NEAR(mesh.volume(), 6e6, 1);
    EXPECT_TRUE(same(mesh.bounds().low, {-110, 0, 0}));
}

TEST(Sweep, APipeIsSolid)
{
    Mesh mesh;
    const auto profile = mesh.addPath(circle({0, 0, 0}, Y_AXIS, Z_AXIS, 10, 12), true, {});
    ASSERT_EQ(profile.faces.size(), 1U);
    EXPECT_EQ(mesh.sweep(profile.faces[0], {{0, 0, 0}, {200, 0, 0}, {200, 300, 0}}, false, {0, 0, 0}), "");
    expectSound(mesh);
    EXPECT_TRUE(mesh.isSolid());
    EXPECT_NEAR(mesh.volume(), circleArea(10, 12) * 500, 1e-2);
}

TEST(Sweep, AroundACircleItMakesARing)
{
    Mesh mesh;
    const auto path = circle({0, 0, 0}, X_AXIS, Y_AXIS, 100, 24);
    const auto profile = mesh.addPath(circle({100, 0, 0}, X_AXIS, Z_AXIS, 10, 8), true, {});
    EXPECT_EQ(mesh.sweep(profile.faces.at(0), path, true, std::vector<char>(24, 1)), "");
    expectSound(mesh);
    EXPECT_TRUE(mesh.isSolid());
    EXPECT_GT(mesh.volume(), 0);
    EXPECT_EQ(mesh.faces.size(), 24U * 8U);
}

TEST(Sweep, HalfADiscMakesABall)
{
    Mesh mesh;
    std::vector<Vec3> half;
    for (int i = 0; i <= 12; ++i)
        half.push_back({100 * std::sin(std::numbers::pi * i / 12), 0, -100 * std::cos(std::numbers::pi * i / 12)});
    const auto profile = mesh.addPath(half, true, {});
    const auto path = circle({0, 0, 0}, X_AXIS, Y_AXIS, 300, 24);
    EXPECT_EQ(mesh.sweep(profile.faces.at(0), path, true, std::vector<char>(24, 1)), "");
    expectSound(mesh);
    EXPECT_TRUE(mesh.isSolid());
    EXPECT_NEAR(mesh.volume(), 4.0 / 3 * std::numbers::pi * 1e6, 0.05e6 * 4);
}

TEST(Sweep, AroundTheTopOfABoxItCutsAChamfer)
{
    Mesh mesh;
    addBox(mesh, {}, {1000, 800, 500});
    // A triangle at the upper corner of the front.
    const auto cut = mesh.addPath({{100, 0, 500}, {0, 0, 400}});
    ASSERT_EQ(mesh.faces.size(), 7U);
    const Id profile = faceAt(mesh, {10, 0, 490});
    ASSERT_NE(profile, NONE);
    EXPECT_EQ(mesh.sweep(profile, {{0, 0, 500}, {1000, 0, 500}, {1000, 800, 500}, {0, 800, 500}}, true, {0, 0, 0, 0}), "");
    expectSound(mesh);
    EXPECT_TRUE(mesh.isSolid());
    // A frustum on top: the volume by the prismatoid formula.
    const double low = 1000 * 800, high = 800 * 600, middle = 900 * 700;
    EXPECT_NEAR(mesh.volume(), low * 400 + 100.0 / 6 * (low + 4 * middle + high), 1);
    EXPECT_EQ(mesh.faces.size(), 10U);
}

TEST(Sweep, SaysWhatIsInTheWay)
{
    Mesh mesh;
    const auto profile = mesh.addPath(rectangle(0, 0, 10, 10), true, {});
    EXPECT_NE(mesh.sweep(profile.faces.at(0), {{0, 0, 0}, {100, 0, 0}}, false, {0, 0}), "");
    EXPECT_EQ(mesh.faces.size(), 1U) << "and nothing has changed";
}
