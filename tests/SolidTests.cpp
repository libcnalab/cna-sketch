// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <chrono>
#include <numbers>

#include "Hand.hpp"
#include "core/Commands.hpp"
#include "core/File.hpp"
#include "core/Solids.hpp"

using namespace sketch;
using solids::Join;
using solids::Operation;

namespace
{
    Mesh box(Vec3 low, Vec3 high)
    {
        Mesh mesh;
        mesh.addPath({low, {high.x, low.y, low.z}, {high.x, high.y, low.z}, {low.x, high.y, low.z}}, true);
        const Id f = *mesh.faces.ids().begin();
        mesh.pushPull(f, mesh.faces[f].plane.normal.z > 0 ? high.z - low.z : low.z - high.z);
        return mesh;
    }
    Mesh prism(Vec3 center, double radius, int sides, double height, double turn = 0)
    {
        Mesh mesh;
        std::vector<Vec3> loop;
        for (int i = 0; i < sides; ++i)
        {
            const double a = turn + 2 * std::numbers::pi * i / sides;
            loop.push_back(center + Vec3{radius * std::cos(a), radius * std::sin(a), 0});
        }
        mesh.addPath(loop, true, {});
        const Id f = *mesh.faces.ids().begin();
        mesh.pushPull(f, mesh.faces[f].plane.normal.z > 0 ? height : -height);
        return mesh;
    }
    Mesh turned(Mesh mesh, const Transform& by)
    {
        mesh.transform(by);
        return mesh;
    }
    /// Joins in all ways and checks what volumes have to fit together.
    void check(const Mesh& a, const Mesh& b, double common = -1)
    {
        ASSERT_TRUE(a.isSolid());
        ASSERT_TRUE(b.isSolid());
        const auto both = join(a, b, Join::Union), shared = join(a, b, Join::Intersect), rest = join(a, b, Join::Subtract), other = join(b, a, Join::Subtract);
        ASSERT_TRUE(both && shared && rest && other);
        for (const auto* one : {&*both, &*shared, &*rest, &*other})
        {
            EXPECT_TRUE(one->problems().empty()) << one->problems().front();
            EXPECT_TRUE(one->empty() || one->isSolid());
        }
        const double va = a.volume(), vb = b.volume(), vs = shared->volume(), slack = 1e-6 * (va + vb);
        if (common >= 0)
        {
            EXPECT_NEAR(vs, common, slack);
        }
        EXPECT_NEAR(both->volume(), va + vb - vs, slack);
        EXPECT_NEAR(rest->volume(), va - vs, slack);
        EXPECT_NEAR(other->volume(), vb - vs, slack);
    }
    Id group(Document& document, const Mesh& mesh, const Transform& at = {}, Id material = NONE)
    {
        document.begin("Group");
        Definition d;
        d.kind = Definition::Kind::Group;
        d.mesh = mesh;
        Instance one;
        one.definition = document.change().definitions.add(std::make_shared<const Definition>(d));
        one.at = at;
        one.material = material;
        const Id made = document.active().instances.add(one);
        document.commit();
        return made;
    }
    const Mesh& meshOf(const Document& document, Id instance) { return document.model().definition(document.activeContent().instances[instance].definition).mesh; }
}

TEST(Solids, BoxesInEveryWay)
{
    const Mesh a = box({0, 0, 0}, {1000, 1000, 1000});
    check(a, box({500, 500, 500}, {1500, 1500, 1500}), 500.0 * 500 * 500); // a corner
    check(a, box({-100, 300, 300}, {1100, 600, 600}), 1000.0 * 300 * 300); // right through
    check(a, box({200, 200, 200}, {800, 800, 800}), 600.0 * 600 * 600); // inside
    check(a, box({2000, 0, 0}, {3000, 1000, 1000}), 0); // beside
    check(a, box({300, 300, -200}, {600, 600, 400}), 300.0 * 300 * 400); // into one face
}

TEST(Solids, BoxesWithCommonPlanes)
{
    const Mesh a = box({0, 0, 0}, {1000, 1000, 1000});
    check(a, box({0, 0, 0}, {1000, 1000, 1000}), 1e9); // the same
    check(a, box({1000, 0, 0}, {2000, 1000, 1000}), 0); // side by side
    check(a, box({1000, 200, 200}, {2000, 800, 800}), 0);
    check(a, box({500, 0, 0}, {1500, 1000, 1000}), 5e8);
    check(a, box({0, 0, 0}, {500, 500, 500}), 125e6);
    check(a, box({250, 250, 0}, {750, 750, 1000}), 25e7); // through from top to bottom
    // Side by side they are one body without a wall and without traces.
    const auto one = join(a, box({1000, 0, 0}, {2000, 1000, 1000}), Join::Union);
    ASSERT_TRUE(one);
    EXPECT_EQ(one->faces.size(), 6U);
    EXPECT_EQ(one->edges.size(), 12U);
    EXPECT_EQ(one->vertices.size(), 8U);
}

TEST(Solids, RoundAndTurned)
{
    const Mesh a = box({0, 0, 0}, {1000, 1000, 1000});
    check(a, prism({500, 500, -100}, 300, 24, 1200));
    check(a, prism({1000, 500, 200}, 300, 24, 500));
    check(a, turned(box({-300, -300, -300}, {300, 300, 300}), Transform::translation({1000, 1000, 1000}) * Transform::rotation({}, normalized({1, 2, 3}), 0.8)));
    // Two pipes across.
    const Mesh pipe = prism({0, 0, -1000}, 300, 24, 2000, 0.05);
    check(pipe, turned(prism({0, 0, -1000}, 250, 20, 2000), Transform::rotation({}, X_AXIS, std::numbers::pi / 2)));
    check(pipe, turned(prism({0, 0, -1000}, 300, 24, 2000, 0.05), Transform::rotation({}, normalized({1, 0.2, 0}), 1.1)));
}

TEST(Solids, FacesTurnedTheWrongWay)
{
    Mesh a = box({0, 0, 0}, {1000, 1000, 1000});
    a.reverse(*a.faces.ids().begin());
    Mesh b = box({500, 500, 500}, {1500, 1500, 1500});
    for (const Id f : b.faces.ids().list())
        b.reverse(f);
    check(a, b, 125e6);
}

TEST(Solids, ManyAtRandom)
{
    unsigned state = 7;
    const auto random = [&](double from, double to) {
        state = state * 1103515245U + 12345U;
        return from + (to - from) * ((state >> 16U) & 0x7fffU) / 32767.0;
    };
    const Mesh a = prism({0, 0, 0}, 1000, 8, 900);
    for (int i = 0; i < 12; ++i)
    {
        SCOPED_TRACE(i);
        const Vec3 axis = normalized({random(-1, 1), random(-1, 1), random(0.1, 1)});
        const Transform at = Transform::translation({random(-900, 900), random(-900, 900), random(-200, 1000)}) * Transform::rotation({}, axis, random(0, 3));
        check(a, turned(prism({0, 0, 0}, random(200, 700), 5 + i % 4, random(300, 1500)), at));
    }
}

TEST(Solids, GroupsAsCommands)
{
    Hand hand;
    Document& document = hand.editor.document;
    document.begin("Paint");
    const Id red = document.change().materials.add(Material{"Red", {200, 0, 0, 255}, ""});
    document.commit();
    const Mesh cube = box({0, 0, 0}, {100, 100, 100});
    const Id body = group(document, cube, {}, red), cutter = group(document, cube, Transform::translation({50, 50, 50}));
    EXPECT_TRUE(commands::isSolid(document, body));
    EXPECT_EQ(commands::combine(document, Operation::Subtract, {cutter, body}), "");
    ASSERT_EQ(document.activeContent().instances.size(), 1U);
    ASSERT_EQ(document.selection().size(), 1U);
    const Id made = document.selection().begin()->id;
    EXPECT_NEAR(meshOf(document, made).volume(), 1e6 - 125e3, 1);
    int painted = 0;
    for (const Id f : meshOf(document, made).faces.ids())
        painted += meshOf(document, made).faces[f].look.front == red ? 1 : 0;
    EXPECT_EQ(painted, 6); // what the cutter has left is not red
    document.undo();
    EXPECT_EQ(document.activeContent().instances.size(), 2U);

    EXPECT_EQ(commands::combine(document, Operation::Trim, {cutter, body}), "");
    EXPECT_EQ(document.activeContent().instances.size(), 2U);
    EXPECT_TRUE(document.activeContent().instances.has(cutter));
    document.undo();
    EXPECT_EQ(commands::combine(document, Operation::Split, {cutter, body}), "");
    double all = 0;
    ASSERT_EQ(document.activeContent().instances.size(), 3U);
    for (const Id i : document.activeContent().instances.ids())
        all += meshOf(document, i).volume();
    EXPECT_NEAR(all, 2e6 - 125e3, 1);
    document.undo();
    // The menus do nothing where nothing can be done, and say why.
    const Id away = group(document, cube, Transform::translation({500, 0, 0}));
    EXPECT_NE(commands::combine(document, Operation::Intersect, {body, away}), "");
    EXPECT_NE(commands::combine(document, Operation::Union, {body}), "");
    Mesh open = cube;
    open.removeFace(*open.faces.ids().begin());
    const Id leaking = group(document, open);
    EXPECT_FALSE(commands::isSolid(document, leaking));
    EXPECT_NE(commands::combine(document, Operation::Union, {body, leaking}), "");
    EXPECT_EQ(document.activeContent().instances.size(), 4U);
}

TEST(Solids, TheOuterShellHasNoHollows)
{
    Hand hand;
    Document& document = hand.editor.document;
    // Six walls around a room.
    std::vector<Id> walls;
    for (const auto& [low, high] : std::vector<std::pair<Vec3, Vec3>>{{{0, 0, 0}, {1000, 1000, 100}}, {{0, 0, 900}, {1000, 1000, 1000}}, {{0, 0, 100}, {100, 1000, 900}}, {{900, 0, 100}, {1000, 1000, 900}}, {{100, 0, 100}, {900, 100, 900}}, {{100, 900, 100}, {900, 1000, 900}}})
        walls.push_back(group(document, box(low, high)));
    EXPECT_EQ(commands::combine(document, Operation::Union, walls), "");
    EXPECT_NEAR(meshOf(document, document.selection().begin()->id).volume(), 1e9 - 512e6, 1); // the room is not wall
    EXPECT_EQ(meshOf(document, document.selection().begin()->id).faces.size(), 12U);
    document.undo();
    EXPECT_EQ(commands::combine(document, Operation::OuterShell, walls), "");
    const Mesh& shell = meshOf(document, document.selection().begin()->id);
    EXPECT_EQ(shell.faces.size(), 6U);
    EXPECT_EQ(shell.edges.size(), 12U);
}

TEST(Solids, WhatGrowsFromAHoleBelongsToTheBody)
{
    const auto body = join(box({0, 0, 0}, {1000, 1000, 1000}), box({300, 300, -200}, {600, 600, 400}), Join::Union);
    ASSERT_TRUE(body);
    for (const Id start : body->faces.ids())
    {
        std::set<Id> edges, faces{start};
        body->connected(edges, faces);
        EXPECT_EQ(faces.size(), body->faces.size());
    }
    // A hollow with something in it, and something in that.
    Mesh nested = box({0, 0, 0}, {1000, 1000, 1000});
    nested.insert(box({100, 100, 100}, {900, 900, 900}), {}, false);
    nested.insert(box({200, 200, 200}, {800, 800, 800}), {}, false);
    EXPECT_NEAR(nested.volume(), 1e9 - 512e6 + 216e6, 1);
    solids::fillHollows(nested);
    EXPECT_EQ(nested.faces.size(), 6U);
    EXPECT_TRUE(nested.problems().empty());
}

TEST(IntersectFaces, WithAGroup)
{
    Hand hand;
    hand.box(1000, 1000, 1000);
    Document& document = hand.editor.document;
    const Id other = group(document, box({0, 0, 0}, {400, 400, 400}), Transform::translation({800, 300, 300}));
    const Id side = [&] {
        for (const Id f : hand.mesh().faces.ids())
            if (hand.mesh().faces[f].plane.contains({1000, 0, 0}) && hand.mesh().faces[f].plane.contains({1000, 500, 500}))
                return f;
        return NONE;
    }();
    document.select({{Entity::Kind::Face, side}});
    EXPECT_EQ(commands::intersectFaces(document, commands::With::Selection), 0U);
    EXPECT_EQ(commands::intersectFaces(document, commands::With::Model), 4U);
    EXPECT_TRUE(document.selection().empty());
    EXPECT_TRUE(hand.mesh().problems().empty());
    EXPECT_EQ(hand.mesh().faces.size(), 7U); // a square in the side
    EXPECT_EQ(document.activeContent().instances.size(), 1U);
    document.undo();
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    // The group chosen instead gives the same lines.
    document.select({{Entity::Kind::Instance, other}});
    EXPECT_EQ(commands::intersectFaces(document, commands::With::Context), 4U);
    EXPECT_EQ(hand.mesh().faces.size(), 7U);
}

TEST(IntersectFaces, InTheOpenGroupWithTheRest)
{
    Hand hand;
    Document& document = hand.editor.document;
    const Id one = group(document, box({0, 0, 0}, {1000, 1000, 1000}), Transform::translation({5000, 0, 0}) * Transform::rotation({}, Z_AXIS, 0.4));
    group(document, box({0, 0, 0}, {1000, 1000, 400}), document.activeContent().instances[one].at * Transform::translation({500, 500, 300}));
    document.open(one);
    hand.editor.selectAll();
    EXPECT_EQ(commands::intersectFaces(document, commands::With::Context), 0U);
    EXPECT_GT(commands::intersectFaces(document, commands::With::Model), 0U);
    EXPECT_TRUE(hand.mesh().problems().empty());
    EXPECT_EQ(hand.mesh().faces.size(), 8U); // two sides have a rectangle at their edge
}

TEST(IntersectFaces, FacesThatPassThroughEachOther)
{
    Hand hand;
    Document& document = hand.editor.document;
    document.begin("Draw");
    Mesh other;
    other.addPath({{0, 0, 0}, {1000, 0, 0}, {1000, 1000, 0}, {0, 1000, 0}}, true);
    Mesh upright;
    upright.addPath({{-200, 500, -500}, {1200, 500, -500}, {1200, 500, 500}, {-200, 500, 500}}, true);
    document.active().mesh.insert(other, {}, false);
    document.active().mesh.insert(upright, {}, false);
    document.commit();
    hand.editor.selectAll();
    EXPECT_EQ(commands::intersectFaces(document, commands::With::Selection), 1U);
    EXPECT_TRUE(hand.mesh().problems().empty());
    EXPECT_EQ(hand.mesh().faces.size(), 3U); // the floor is in two; the wall has a slit in it only
}

TEST(SolidTools, TheUserClicksTwoGroups)
{
    Hand hand;
    Document& document = hand.editor.document;
    const Mesh cube = box({0, 0, 0}, {1000, 1000, 1000});
    const Id a = group(document, cube), b = group(document, cube, Transform::translation({500, -500, 500}));
    Camera camera;
    camera.eye = {4000, -6000, 4500};
    camera.target = {700, 0, 700};
    hand.editor.setCamera(camera);
    hand.editor.use(ToolKind::Subtract);
    hand.click({100, 0, 200}); // the front of a, where b does not hide it
    EXPECT_TRUE(hand.editor.tool().isBusy());
    hand.click({1200, -500, 1200});
    ASSERT_EQ(document.activeContent().instances.size(), 1U) << "a is taken away from b";
    const Box left = document.model().bounds();
    EXPECT_LT(distance(left.low, {500, -500, 500}), 1e-6);
    EXPECT_LT(distance(left.high, {1500, 500, 1500}), 1e-6);
    EXPECT_NEAR(meshOf(document, document.selection().begin()->id).volume(), 1e9 - 125e6, 1);
    document.undo();
    // With both selected there is nothing to click.
    document.select({{Entity::Kind::Instance, a}, {Entity::Kind::Instance, b}});
    hand.editor.use(ToolKind::Union);
    ASSERT_EQ(document.activeContent().instances.size(), 1U);
    EXPECT_NEAR(meshOf(document, document.selection().begin()->id).volume(), 2e9 - 125e6, 1);
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::Select);
}

namespace
{
    void expectSame(const Transform& a, const Transform& b)
    {
        for (const auto& [p, q] : {std::pair{a.x, b.x}, {a.y, b.y}, {a.z, b.z}, {a.t, b.t}})
            EXPECT_LT(distance(p, q), 1e-6) << p.x << ' ' << p.y << ' ' << p.z << " / " << q.x << ' ' << q.y << ' ' << q.z;
    }
}

TEST(Axes, PlacedByThreeClicks)
{
    Hand hand;
    hand.box(1000, 1000, 1000);
    Camera camera;
    camera.eye = {4000, -6000, 4500};
    camera.target = {500, 500, 700};
    hand.editor.setCamera(camera);
    Document& document = hand.editor.document;
    hand.editor.use(ToolKind::Axes);
    hand.click({1000, 0, 1000});
    hand.click({1000, 1000, 1000}); // red goes where green went
    hand.move({500, 500, 1000});
    bool upright = false; // blue still points up while green is asked for
    for (const auto& line : hand.editor.overlay().lines)
        upright = upright || (line.color == colors::BLUE && normalized(line.b - line.a).z > 0.999);
    EXPECT_TRUE(upright);
    hand.click({0, 0, 1000});
    const Transform expected{{0, 1, 0}, {-1, 0, 0}, {0, 0, 1}, {1000, 0, 1000}};
    expectSame(document.model().axes, expected);
    expectSame(hand.editor.axes(), expected);
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::PushPull);
    document.undo();
    EXPECT_TRUE(document.model().axes.isIdentity());
    document.redo();
    // What is typed counts from them.
    hand.editor.use(ToolKind::Line);
    hand.click({1000, 0, 1000});
    EXPECT_TRUE(hand.editor.enter("[0;0;500]"));
    EXPECT_NE(hand.mesh().findVertex({1000, 0, 1500}), NONE);
    // Escape leaves them.
    hand.editor.use(ToolKind::Axes);
    hand.click({0, 0, 1000});
    hand.editor.key(Key::Escape, true, {});
    EXPECT_FALSE(hand.editor.tool().isBusy());
    expectSame(document.model().axes, expected);
}

TEST(Axes, OfAGroupChangeNothingThatIsSeen)
{
    Hand hand;
    Document& document = hand.editor.document;
    const Transform at = Transform::translation({3000, 200, 0}) * Transform::rotation({}, Z_AXIS, 0.3) * Transform::scaling({}, {2, 2, 2});
    const Id one = group(document, box({0, 0, 0}, {500, 400, 300}), at);
    const Id again = [&] {
        document.begin("Copy");
        Instance copy = document.activeContent().instances[one];
        copy.at = Transform::translation({-3000, 0, 0}) * Transform::scaling({}, {-1, 1, 1});
        const Id made = document.active().instances.add(copy);
        document.commit();
        return made;
    }();
    const auto corners = [&](Id i) {
        std::vector<Vec3> all;
        const Mesh& mesh = meshOf(document, i);
        for (const Id v : mesh.vertices.ids())
            all.push_back(document.activeContent().instances[i].at.point(mesh.position(v)));
        return all;
    };
    const auto first = corners(one), second = corners(again);
    const Transform axes = Transform::translation(at.point({500, 400, 300})) * Transform::rotation({}, normalized({1, 1, 0}), 1.0);
    commands::setAxes(document, axes, one);
    const auto firstNow = corners(one), secondNow = corners(again);
    ASSERT_EQ(first.size(), firstNow.size());
    for (std::size_t i = 0; i < first.size(); ++i)
    {
        EXPECT_LT(distance(first[i], firstNow[i]), 1e-6);
        EXPECT_LT(distance(second[i], secondNow[i]), 1e-6);
    }
    EXPECT_TRUE(meshOf(document, one).problems().empty());
    document.open(one);
    expectSame(hand.editor.axes(), axes);
    document.close();
    document.undo();
    expectSame(document.activeContent().instances[one].at, at);
}

TEST(Axes, ScenesAndFilesKeepThem)
{
    Hand hand;
    Document& document = hand.editor.document;
    const Transform axes = Transform::translation({100, 200, 300}) * Transform::rotation({}, Z_AXIS, 0.5);
    commands::setAxes(document, axes);
    commands::change(document, "Scene", [&](Model& m) { m.scenes.push_back(commands::sceneOf(document, hand.editor.camera(), "One")); });
    commands::setAxes(document, {});
    commands::show(document, document.model().scenes[0]);
    expectSame(document.model().axes, axes);
    const auto back = file::read(file::write({document.model(), hand.editor.camera(), {}}));
    expectSame(back.model.axes, axes);
    ASSERT_EQ(back.model.scenes.size(), 1U);
    EXPECT_TRUE(back.model.scenes[0].keepsAxes);
    expectSame(back.model.scenes[0].axes, axes);
    // New groups lie along them.
    document.begin("Draw");
    document.mesh().addPath({{0, 0, 0}, {500, 0, 0}, {500, 500, 0}, {0, 500, 0}}, true);
    document.commit();
    hand.editor.selectAll();
    const Id made = commands::makeInstance(document, Definition::Kind::Group);
    const Transform& at = document.activeContent().instances[made].at;
    EXPECT_LT(distance(at.x, axes.x), 1e-9);
    EXPECT_NEAR(meshOf(document, made).bounds().low.x, 0, 1e-6);
}
