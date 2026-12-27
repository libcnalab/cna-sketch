// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "Hand.hpp"
#include "core/Terrain.hpp"

using namespace sketch;

namespace
{
    double seenArea(const Mesh& mesh)
    {
        double sum = 0;
        for (const Id f : mesh.faces.ids())
            sum += mesh.area(f) * mesh.faces[f].plane.normal.z;
        return sum;
    }
    void expectSound(const Mesh& mesh)
    {
        const auto problems = mesh.problems();
        EXPECT_TRUE(problems.empty()) << problems.front();
        for (const Id f : mesh.faces.ids())
            EXPECT_GT(mesh.faces[f].plane.normal.z, 0);
        for (const Id e : mesh.edges.ids())
            EXPECT_LE(mesh.edges[e].faces.size(), 2U);
    }
    double heightAt(const Mesh& mesh, double x, double y)
    {
        for (const Id f : mesh.faces.ids())
        {
            const Plane& plane = mesh.faces[f].plane;
            const double z = (plane.offset - plane.normal.x * x - plane.normal.y * y) / plane.normal.z;
            if (mesh.faceContains(f, {x, y, z}))
                return z;
        }
        return std::nan("");
    }
    terrain::Lines ring(double radius, double z, int sides, Vec3 middle = {})
    {
        terrain::Lines all;
        const auto at = [&](int i) {
            const double a = 2 * std::numbers::pi * i / sides;
            return middle + Vec3{radius * std::cos(a), radius * std::sin(a), z};
        };
        for (int i = 0; i < sides; ++i)
            all.emplace_back(at(i), at(i + 1));
        return all;
    }
}

TEST(Terrain, TrianglesBetweenPoints)
{
    // A regular field, where four points are always on one circle, and one that is not regular.
    std::vector<Vec2> field;
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 12; ++x)
            field.push_back({x * 100.0, y * 100.0});
    double area = 0;
    const auto sum = [&](const std::vector<Vec2>& points, const auto& triangles) {
        area = 0;
        for (const auto& t : triangles)
        {
            const Vec2 a = points[static_cast<std::size_t>(t[0])], b = points[static_cast<std::size_t>(t[1])], c = points[static_cast<std::size_t>(t[2])];
            const double one = ((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) / 2;
            EXPECT_GT(one, 0);
            area += one;
        }
        return area;
    };
    const auto even = terrain::triangulated(field, {{0, 143}, {5, 137}});
    EXPECT_NEAR(sum(field, even), 1100.0 * 1100, 1);
    EXPECT_EQ(even.size(), 242U);
    unsigned state = 3;
    std::vector<Vec2> wild{{0, 0}, {1000, 0}, {1000, 1000}, {0, 1000}};
    const auto random = [&] {
        state = state * 1103515245U + 12345U;
        return 1 + 998 * ((state >> 16U) & 0x7fffU) / 32767.0;
    };
    for (int i = 0; i < 400; ++i)
    {
        const double x = random();
        wild.push_back({x, random()});
    }
    // Lines that do not cross each other, each much longer than the best triangles would have them.
    const auto side = [&](int a, int b, int c) {
        const Vec2 p = wild[static_cast<std::size_t>(b)] - wild[static_cast<std::size_t>(a)], q = wild[static_cast<std::size_t>(c)] - wild[static_cast<std::size_t>(a)];
        return p.x * q.y - p.y * q.x > 0;
    };
    const auto cross = [&](std::pair<int, int> a, std::pair<int, int> b) { return side(a.first, a.second, b.first) != side(a.first, a.second, b.second) && side(b.first, b.second, a.first) != side(b.first, b.second, a.second); };
    std::vector<std::pair<int, int>> lines;
    for (int i = 4; i + 1 < 404 && lines.size() < 6; i += 2)
        if (const std::pair one{i, i + 1}; length(wild[static_cast<std::size_t>(i)] - wild[static_cast<std::size_t>(i + 1)]) > 250 && std::ranges::none_of(lines, [&](const auto& other) { return cross(one, other); }))
            lines.push_back(one);
    ASSERT_GE(lines.size(), 4U);
    const auto all = terrain::triangulated(wild, lines);
    EXPECT_NEAR(sum(wild, all), 1e6, 1);
    const auto has = [&](int a, int b) { return std::ranges::any_of(all, [&](const auto& t) { return std::ranges::count(t, a) + std::ranges::count(t, b) == 2; }); };
    for (const auto& [a, b] : lines)
        EXPECT_TRUE(has(a, b)) << a << " to " << b;
    const auto free = terrain::triangulated(wild, {});
    EXPECT_NEAR(sum(wild, free), 1e6, 1);
    EXPECT_TRUE(terrain::triangulated({{0, 0}, {1, 0}, {2, 0}}, {}).empty());
}

TEST(Terrain, FromContours)
{
    terrain::Lines lines = ring(3000, 0, 48);
    for (const auto& more : {ring(2000, 300, 36, {100, 50, 0}), ring(900, 700, 24)})
        lines.insert(lines.end(), more.begin(), more.end());
    const Mesh hill = terrain::fromContours(lines);
    expectSound(hill);
    EXPECT_EQ(hill.vertices.size(), 48U + 36 + 24);
    EXPECT_NEAR(heightAt(hill, 0, 0), 700, 1e-6);
    for (const auto& [a, b] : lines)
        EXPECT_NE(hill.findEdge(hill.findVertex(a), hill.findVertex(b)), NONE);
    EXPECT_GT(heightAt(hill, 1450, 0), 300);
    EXPECT_LT(heightAt(hill, 1450, 0), 700);
    EXPECT_TRUE(terrain::fromContours({{{0, 0, 0}, {100, 0, 0}}}).empty());
}

TEST(Terrain, BendingAGrid)
{
    Mesh ground = terrain::grid(-10000, 8000, 1000);
    expectSound(ground);
    EXPECT_EQ(ground.faces.size(), 160U);
    EXPECT_NEAR(ground.bounds().low.x, -10000, 1e-9);
    EXPECT_TRUE(terrain::smoove(ground, {-5000, 4000, 0}, 3000, 1500));
    expectSound(ground);
    EXPECT_NEAR(ground.bounds().high.z, 1500, 1e-9);
    EXPECT_NEAR(heightAt(ground, -5000, 4000), 1500, 1e-6);
    EXPECT_NEAR(heightAt(ground, -9000, 1000), 0, 1e-6);
    EXPECT_NEAR(seenArea(ground), 80e6, 1);
    EXPECT_FALSE(terrain::smoove(ground, {50000, 0, 0}, 3000, 100));
    EXPECT_TRUE(terrain::grid(1e6, 1e6, 10).empty()) << "too many";
    // A face that was one piece can be bent, too.
    Mesh plain;
    plain.addPath({{0, 0, 0}, {1000, 0, 0}, {1000, 1000, 0}, {0, 1000, 0}}, true);
    if (plain.faces[*plain.faces.ids().begin()].plane.normal.z < 0)
        plain.reverse(*plain.faces.ids().begin());
    EXPECT_TRUE(terrain::smoove(plain, {0, 0, 0}, 500, 200));
    expectSound(plain);
    EXPECT_NEAR(plain.bounds().high.z, 200, 1e-9);
}

TEST(Terrain, FinerAndOtherEdges)
{
    Mesh ground = terrain::grid(4000, 4000, 1000);
    terrain::smoove(ground, {2000, 2000, 0}, 2500, 800);
    const auto all = ground.faces.ids().list();
    EXPECT_TRUE(terrain::refine(ground, {all[5], all[6], all[20]}));
    expectSound(ground);
    EXPECT_NEAR(seenArea(ground), 16e6, 1);
    EXPECT_GT(ground.faces.size(), all.size() + 9);
    const Id face = ground.faces.ids().list().front();
    const auto corners = ground.triangles(face);
    const std::size_t before = ground.faces.size();
    const Id point = terrain::addPoint(ground, face, (corners[0] + corners[1] + corners[2]) / 3);
    ASSERT_NE(point, NONE);
    EXPECT_EQ(ground.faces.size(), before + 2);
    EXPECT_EQ(terrain::addPoint(ground, ground.faces.ids().list().front(), {-1e5, 0, 0}), NONE);
    int turned = 0;
    for (const Id e : ground.edges.ids().list())
        if (ground.edges.has(e) && ground.edges[e].soft && terrain::flip(ground, e) != NONE && ++turned == 10)
            break;
    EXPECT_EQ(turned, 10);
    expectSound(ground);
    EXPECT_NEAR(seenArea(ground), 16e6, 1);
    for (const Id e : ground.edges.ids())
        if (ground.edges[e].faces.size() == 1)
        {
            EXPECT_EQ(terrain::flip(ground, e), NONE);
            break;
        }
}

TEST(Terrain, DrapedLines)
{
    Mesh ground = terrain::grid(6000, 6000, 1000);
    terrain::smoove(ground, {3000, 3000, 0}, 3000, 1200);
    const double area = seenArea(ground);
    EXPECT_GT(terrain::drape(ground, ring(1500, 9000, 12, {3100, 2900, 0})), 12U);
    expectSound(ground);
    EXPECT_NEAR(seenArea(ground), area, 1);
    // All of the way there are lines that are seen.
    const auto way = ring(1500, 0, 12, {3100, 2900, 0});
    double seen = 0, whole = 0;
    for (const auto& [from, to] : way)
    {
        whole += distance(from, to);
        const auto isOver = [&](Vec3 p) {
            p.z = 0;
            return distance(from, p) + distance(p, to) - distance(from, to) < 1e-3;
        };
        for (const Id e : ground.edges.ids())
            if (const auto [a, b] = ground.ends(e); !ground.edges[e].soft && isOver(a) && isOver(b))
                seen += std::hypot(a.x - b.x, a.y - b.y);
    }
    EXPECT_NEAR(seen, whole, 1);
    EXPECT_EQ(terrain::drape(ground, {{{-9000, 0, 0}, {-8000, 0, 0}}}), 0U);
}

TEST(Terrain, AStampedHouse)
{
    for (const bool ell : {false, true})
    {
        Mesh ground = terrain::grid(12000, 12000, 1000);
        terrain::smoove(ground, {5000, 5000, 0}, 6000, 2500);
        terrain::Outline plan = ell ? terrain::Outline{{4000, 4000}, {8000, 4300}, {7900, 6000}, {6000, 5900}, {5900, 8000}, {3900, 7900}} : terrain::Outline{{4000, 4000}, {7000, 4500}, {6500, 7500}, {3500, 7000}};
        EXPECT_EQ(terrain::stamp(ground, {plan}, 1800, 700), "");
        expectSound(ground);
        EXPECT_NEAR(seenArea(ground), 144e6, 144e6 * 1e-5);
        EXPECT_NEAR(heightAt(ground, 4500, 5000), 1800, 1e-6);
        EXPECT_NEAR(heightAt(ground, 11500, 11500), 0, 1e-6) << "far away nothing has changed";
        const Mesh before = ground;
        EXPECT_NE(terrain::stamp(ground, {{{11000, 11000}, {13000, 11000}, {13000, 13000}}}, 0, 500), "");
        EXPECT_EQ(ground.faces.size(), before.faces.size()) << "nothing has happened";
    }
}

TEST(Terrain, WhatABodyStandsOn)
{
    Hand hand;
    hand.box(1000, 600, 500);
    std::vector<solids::Flat> faces;
    for (const Id f : hand.mesh().faces.ids())
        faces.push_back(solids::flatOf(hand.mesh(), f));
    const auto plan = terrain::footprintOf(faces);
    ASSERT_EQ(plan.size(), 1U);
    EXPECT_EQ(plan[0].size(), 4U);
    EXPECT_TRUE(terrain::footprintOf({}).empty());
}

TEST(Stamp, TheFootprintOfAGroundOfManyTrianglesIsItsRim)
{
    Mesh ground = terrain::grid(8000, 5000, 100);
    std::map<Id, Vec3> to;
    for (const Id v : ground.vertices.ids())
        if (const Vec3 p = ground.position(v); p.x > 0 && p.y > 0 && p.x < 8000 && p.y < 5000)
            to.emplace(v, p + Vec3{0, 0, 50 * std::sin(p.x / 700) * std::cos(p.y / 900)});
    // A gap in it does not matter: what is stamped has a full bottom.
    ground.moveVertices(to);
    std::vector<solids::Flat> faces;
    for (const Id f : ground.faces.ids())
        if (const Vec3 p = ground.points(ground.faces[f].outer)[0]; !(p.x == 4000 && p.y == 2500))
            faces.push_back(solids::flatOf(ground, f));
    for (auto& face : faces)
        face.box.high.z = 1000; // none lies flat at the bottom
    const auto plan = terrain::footprintOf(faces);
    ASSERT_EQ(plan.size(), 1U);
    double area = 0;
    for (std::size_t i = 0; i < plan[0].size(); ++i)
    {
        const Vec2 a = plan[0][i], b = plan[0][(i + 1) % plan[0].size()];
        area += (a.x * b.y - a.y * b.x) / 2;
    }
    EXPECT_NEAR(area, 8000.0 * 5000, 1);
}

// ---- with the tools --------------------------------------------------------------------------------

namespace
{
    /// Sees 12 m of ground.
    void stepBack(Hand& hand)
    {
        Camera camera;
        camera.eye = {6000, -14000, 14000};
        camera.target = {5000, 5000, 0};
        hand.editor.setCamera(camera);
    }
    void makeGround(Hand& hand)
    {
        stepBack(hand);
        hand.use(ToolKind::FromScratch);
        ASSERT_TRUE(hand.type("1m"));
        hand.click({0, 0, 0});
        hand.move({4000, 0, 0});
        ASSERT_TRUE(hand.type("10m"));
        hand.move({10000, 3000, 0});
        ASSERT_TRUE(hand.type("10m"));
    }
    const Definition& groundOf(const Hand& hand)
    {
        const auto& active = hand.editor.document.activeContent();
        for (const Id i : active.instances.ids())
            if (const Definition& d = hand.editor.document.model().definition(active.instances[i].definition); d.name == "Ground")
                return d;
        throw std::runtime_error("no ground");
    }
}

TEST(SandboxTools, GroundIsMadeAndBent)
{
    Hand hand;
    makeGround(hand);
    ASSERT_EQ(hand.editor.document.activeContent().instances.size(), 1U);
    EXPECT_EQ(groundOf(hand).mesh.faces.size(), 200U);
    // With the mouse alone it goes to whole squares.
    hand.use(ToolKind::FromScratch);
    hand.click({-3000, 0, 0});
    hand.click({-3000, 2200, 0});
    hand.click({-5900, 2000, 0});
    EXPECT_EQ(hand.editor.document.activeContent().instances.size(), 2U);
    hand.editor.undo();

    // From outside the group it only tells what to do.
    hand.use(ToolKind::Smoove);
    ASSERT_TRUE(hand.type("4m"));
    hand.click({5200, 5100, 0});
    EXPECT_FALSE(hand.editor.document.isRunning());
    EXPECT_EQ(hand.messages.size(), 1U);
    const Id group = *hand.editor.document.activeContent().instances.ids().begin();
    hand.editor.document.open(group);
    hand.click({5000.5, 5000.5, 0});
    ASSERT_TRUE(hand.editor.document.isRunning());
    hand.move({5000, 5000, 1000});
    EXPECT_NEAR(hand.mesh().bounds().high.z, 1000, 60);
    ASSERT_TRUE(hand.type("2m"));
    EXPECT_FALSE(hand.editor.document.isRunning());
    EXPECT_NEAR(hand.mesh().bounds().high.z, 2000, 1);
    expectSound(hand.mesh());
    hand.editor.undo();
    EXPECT_NEAR(hand.mesh().bounds().high.z, 0, 1e-9);
    hand.editor.redo();

    hand.use(ToolKind::AddDetail);
    const std::size_t before = hand.mesh().faces.size();
    hand.click({700, 300, 0});
    hand.press(Key::Escape);
    EXPECT_EQ(hand.mesh().faces.size(), before);
    hand.click({700, 300, 0});
    ASSERT_TRUE(hand.type("500"));
    EXPECT_EQ(hand.mesh().faces.size(), before + 2);
    EXPECT_NEAR(heightAt(hand.mesh(), 700, 300), 500, 20);
    hand.editor.document.select({{Entity::Kind::Face, hand.mesh().faces.ids().list().front()}});
    expectSound(hand.mesh());

    hand.use(ToolKind::FlipEdge);
    const Id p = hand.mesh().findVertex({1000, 0, 0}), q = hand.mesh().findVertex({2000, 1000, 0});
    ASSERT_NE(hand.mesh().findEdge(p, q), NONE);
    hand.click({1500, 500, 0});
    EXPECT_EQ(hand.mesh().findEdge(p, q), NONE);
    EXPECT_NE(hand.mesh().findEdge(hand.mesh().findVertex({2000, 0, 0}), hand.mesh().findVertex({1000, 1000, 0})), NONE);
    expectSound(hand.mesh());
}

TEST(SandboxTools, SelectedFacesAreDivided)
{
    Hand hand;
    makeGround(hand);
    hand.editor.document.open(*hand.editor.document.activeContent().instances.ids().begin());
    hand.editor.selectAll();
    hand.use(ToolKind::AddDetail);
    hand.click({700, 300, 0});
    EXPECT_EQ(hand.mesh().faces.size(), 800U);
    expectSound(hand.mesh());
    EXPECT_FALSE(hand.editor.document.isRunning());
}

TEST(SandboxTools, StampAndDrape)
{
    Hand hand;
    makeGround(hand);
    Document& document = hand.editor.document;
    const Id ground = *document.activeContent().instances.ids().begin();
    document.begin("Bend");
    commands::onGround(document, {ground}, [](Mesh& mesh) { terrain::smoove(mesh, {4000, 4000, 0}, 5000, 1500); });
    document.commit();
    document.begin("House");
    Mesh::Drawing drawing;
    const std::vector<Vec3> plan{{3500, 3500, 4000}, {6500, 3500, 4000}, {6500, 5500, 4000}, {3500, 5500, 4000}};
    document.mesh().addPath(plan, true, drawing);
    document.commit();
    const Id roof = *hand.mesh().faces.ids().begin();
    document.select({{Entity::Kind::Face, roof}});

    hand.use(ToolKind::Drape);
    const auto told = hand.messages.size();
    hand.click({5000, 4500, 4000});
    EXPECT_EQ(hand.messages.size(), told + 1) << "it is not its own ground";
    hand.click({8500, 1500, 0});
    EXPECT_FALSE(document.isRunning());
    int seen = 0;
    const Mesh draped = groundOf(hand).mesh;
    expectSound(draped);
    for (const Id e : draped.edges.ids())
        if (const auto [a, b] = draped.ends(e); !draped.edges[e].soft && std::abs(a.x - 3500) < 1e-6 && std::abs(b.x - 3500) < 1e-6)
            ++seen;
    EXPECT_GE(seen, 2);
    hand.editor.undo();

    document.select({{Entity::Kind::Face, roof}});
    hand.use(ToolKind::Stamp);
    ASSERT_TRUE(hand.type("800"));
    hand.click({8500, 1500, 0});
    ASSERT_TRUE(document.isRunning()) << (hand.messages.empty() ? "" : hand.messages.back());
    ASSERT_TRUE(hand.type("900"));
    EXPECT_FALSE(document.isRunning());
    const Mesh& pressed = groundOf(hand).mesh;
    expectSound(pressed);
    EXPECT_NEAR(heightAt(pressed, 5000, 4500), 900, 1e-6);
    EXPECT_NEAR(heightAt(pressed, 9500, 9500), 0, 1);
    EXPECT_NEAR(seenArea(pressed), 1e8, 1000);
    EXPECT_NEAR(hand.mesh().bounds().low.z, 4000, 1e-9) << "the house stays where it was";
}

TEST(SandboxTools, GroundFromSelectedLines)
{
    Hand hand;
    stepBack(hand);
    Document& document = hand.editor.document;
    document.begin("Contours");
    Mesh::Drawing drawing;
    drawing.makeFaces = false;
    for (const auto& more : {ring(4000, 0, 24, {5000, 5000, 0}), ring(2000, 800, 24, {5000, 5000, 0})})
        for (const auto& [a, b] : more)
        {
            const Vec3 ends[]{a, b};
            document.mesh().addPath(ends, false, drawing);
        }
    document.commit();
    EXPECT_EQ(commands::makeGround(document), NONE) << "nothing is selected";
    EXPECT_FALSE(document.isRunning());
    hand.editor.selectAll();
    const Id made = commands::makeGround(document);
    ASSERT_NE(made, NONE);
    EXPECT_EQ(document.undoName(), "From Contours");
    const Box box = document.model().bounds();
    EXPECT_NEAR(box.high.z, 800, 1e-6);
    expectSound(groundOf(hand).mesh);
}

TEST(Smoove, GoesAlongWhatIsSelected)
{
    Hand hand;
    Camera camera;
    camera.eye = {5000, -9000, 9000};
    camera.target = {5000, 5000, 0};
    hand.editor.setCamera(camera);
    Document& document = hand.editor.document;
    const Id group = commands::makeGrid(document, {}, 10000, 10000, 1000);
    document.open(group);
    Selection ridge;
    for (const Id e : hand.mesh().edges.ids())
        if (const auto [a, b] = hand.mesh().ends(e); std::abs(a.y - 5000) < 1 && std::abs(b.y - 5000) < 1 && a.x > 1999 && a.x < 8001 && b.x > 1999 && b.x < 8001)
            ridge.insert({Entity::Kind::Edge, e});
    ASSERT_EQ(ridge.size(), 6U);
    document.select(ridge);
    hand.use(ToolKind::Smoove);
    ASSERT_TRUE(hand.type("2500"));
    hand.click({4500, 800, 0});
    ASSERT_TRUE(document.isRunning());
    ASSERT_TRUE(hand.type("1500"));
    const auto heightAt = [&](double x, double y) {
        for (const Id v : hand.mesh().vertices.ids())
            if (const Vec3 p = hand.mesh().position(v); std::hypot(p.x - x, p.y - y) < 1)
                return p.z;
        return -1.0;
    };
    for (const double x : {2000, 5000, 8000})
        EXPECT_NEAR(heightAt(x, 5000), 1500, 1e-6);
    EXPECT_NEAR(heightAt(5000, 6000), heightAt(3000, 4000), 1e-6);
    EXPECT_GT(heightAt(5000, 6000), 500);
    EXPECT_NEAR(heightAt(5000, 8000), 0, 1e-9);
    EXPECT_NEAR(heightAt(4000, 1000), 0, 1e-9);
    EXPECT_EQ(document.selection(), ridge);
    EXPECT_TRUE(hand.mesh().problems().empty());
}
