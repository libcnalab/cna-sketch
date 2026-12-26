// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <numbers>

#include "Hand.hpp"
#include "core/Commands.hpp"
#include "core/File.hpp"
#include "core/Library.hpp"
#include "core/Openings.hpp"

using namespace sketch;
using Glue = Definition::Glue;

namespace
{
    /// A house of 4 x 3 x 2.5 m, looked at from the front and the right, with the front at y = 0.
    struct House : Hand
    {
        House()
        {
            Camera camera;
            camera.eye = {7000, -9000, 5000};
            camera.target = {2000, 1500, 1000};
            editor.setCamera(camera);
            box(4000, 3000, 2500);
            use(ToolKind::Select);
            editor.document.clearSelection();
        }
        const Definition& root() const { return editor.document.model().root(); }
        const Model& model() const { return editor.document.model(); }
        Id faceAt(Vec3 p) const
        {
            for (const Id f : mesh().faces.ids())
                if (mesh().faces[f].plane.contains(p) && mesh().faceContains(f, p))
                    return f;
            return NONE;
        }
        double area(Vec3 p) const { return areaOf(model(), editor.document.activeContent(), faceAt(p)); }
        commands::Clip clip(const char* name) const
        {
            const auto& entry = *std::ranges::find(library::components(), name, &library::ComponentEntry::name);
            return commands::clipOf(entry.build(), entry.name);
        }
        /// Puts one from the library with its lower left corner at a point of the model.
        Id put(const char* name, Vec3 p)
        {
            editor.place(clip(name), "Place Component");
            move(p);
            click(p);
            const auto& instances = editor.document.activeContent().instances;
            Id last = NONE;
            for (const Id i : instances.ids())
                last = i;
            return last;
        }
        const Instance& instance(Id i) const { return editor.document.activeContent().instances[i]; }
        /// Whether a line from the eye through a point of the front goes on behind it.
        bool isOpen(Vec3 p)
        {
            const auto hit = editor.view().faceAlong({editor.camera().eye, normalized(p - editor.camera().eye)});
            return !hit || !hit->isActive() || distance(hit->point, p) > 1;
        }
    };
    constexpr double WALL = 4000.0 * 2500;
}

TEST(Openings, SticksOnlyWhereItShould)
{
    const Vec3 slope = normalized({0, 1, 1});
    EXPECT_FALSE(sticksTo(Glue::None, X_AXIS));
    EXPECT_TRUE(sticksTo(Glue::Any, slope));
    EXPECT_TRUE(sticksTo(Glue::Horizontal, -Z_AXIS));
    EXPECT_FALSE(sticksTo(Glue::Horizontal, slope));
    EXPECT_TRUE(sticksTo(Glue::Vertical, Y_AXIS));
    EXPECT_FALSE(sticksTo(Glue::Vertical, slope));
    EXPECT_TRUE(sticksTo(Glue::Sloped, slope));
    EXPECT_FALSE(sticksTo(Glue::Sloped, Z_AXIS));
    const Transform on = frameOn({1, 2, 3}, -Y_AXIS);
    EXPECT_LT(distance(on.x, X_AXIS), 1e-12); // to the right, seen from the front
    EXPECT_LT(distance(on.y, Z_AXIS), 1e-12);
    EXPECT_FALSE(on.isMirrored());
}

TEST(Openings, AWindowOpensTheWall)
{
    House h;
    const Id window = h.put("Window", {1000, 0, 900});
    ASSERT_NE(window, NONE);
    EXPECT_TRUE(h.instance(window).glued);
    EXPECT_LT(distance(h.instance(window).at.t, {1000, 0, 900}), 1e-6);
    EXPECT_NEAR(h.area({10, 0, 10}), WALL - 800 * 1000, 1);
    EXPECT_NEAR(h.mesh().area(h.faceAt({10, 0, 10})), WALL, 1); // the face itself is whole
    EXPECT_TRUE(h.mesh().problems().empty());
    // The other walls are as they were.
    EXPECT_NEAR(h.area({4000, 10, 10}), 3000.0 * 2500, 1);
    EXPECT_FALSE(h.isOpen({500, 0, 1500}));
    EXPECT_TRUE(h.isOpen({1400, 0, 1400}));
    h.editor.undo();
    EXPECT_NEAR(h.area({10, 0, 10}), WALL, 1);
}

TEST(Openings, ItTurnsToTheWall)
{
    House h;
    const Id side = h.put("Window", {4000, 1000, 900});
    EXPECT_TRUE(h.instance(side).glued);
    EXPECT_LT(distance(normalized(h.instance(side).at.z), X_AXIS), 1e-9);
    EXPECT_LT(distance(normalized(h.instance(side).at.y), Z_AXIS), 1e-9);
    EXPECT_NEAR(h.area({4000, 10, 10}), 3000.0 * 2500 - 800 * 1000, 1);
    // On the roof a window for walls does not stick, and stands upright.
    const Id roof = h.put("Window", {2000, 1500, 2500});
    EXPECT_FALSE(h.instance(roof).glued);
    EXPECT_LT(distance(h.instance(roof).at.y, Z_AXIS), 1e-9);
    EXPECT_NEAR(h.area({10, 10, 2500}), 4000.0 * 3000, 1);
}

TEST(Openings, ADoorAtTheFloorAndOneOverTheBorder)
{
    House h;
    h.put("Door", {1000, 0, 0});
    EXPECT_NEAR(h.area({10, 0, 10}), WALL - 900 * 2100, 1);
    House over;
    const Id door = over.put("Door", {1000, 0, 0});
    over.editor.document.begin("Move");
    over.editor.document.active().instances[door].at.t = {3500, 0, 0};
    over.editor.document.commit();
    EXPECT_NEAR(over.area({10, 0, 10}), WALL - 500 * 2100, 1);
}

TEST(Openings, SeveralInOneWall)
{
    House h;
    h.put("Door", {200, 0, 0});
    h.put("Window", {1500, 0, 900});
    h.put("Window", {2800, 0, 900});
    EXPECT_NEAR(h.area({10, 0, 10}), WALL - 900 * 2100 - 2 * 800 * 1000, 1);
}

TEST(Openings, MovingSlidesOnTheWall)
{
    House h;
    const Id window = h.put("Window", {1000, 0, 900});
    h.editor.document.select({{Entity::Kind::Instance, window}});
    h.use(ToolKind::Move);
    h.click({500, 0, 300});
    h.move({1000, -400, 500}); // away from the wall
    EXPECT_NEAR(h.instance(window).at.t.y, 0, 1e-6);
    h.click({1500, 0, 600});
    EXPECT_LT(distance(h.instance(window).at.t, {2000, 0, 1200}), 5);
    EXPECT_NEAR(h.area({10, 0, 10}), WALL - 800 * 1000, 1);
    ASSERT_TRUE(h.type("<100,700,0>"));
    EXPECT_NEAR(h.instance(window).at.t.x, 1100, 1e-6);
    EXPECT_NEAR(h.instance(window).at.t.y, 0, 1e-6);
    // Without glue it goes where it is taken, and the wall is whole.
    EXPECT_TRUE(commands::canUnglue(h.editor.document));
    commands::setGlued(h.editor.document, false);
    EXPECT_NEAR(h.area({10, 0, 10}), WALL, 1);
    EXPECT_TRUE(commands::canGlue(h.editor.document));
    commands::setGlued(h.editor.document, true);
    EXPECT_NEAR(h.area({10, 0, 10}), WALL - 800 * 1000, 1);
}

TEST(Openings, ACopySticksToo)
{
    House h;
    const Id window = h.put("Window", {300, 0, 900});
    h.editor.document.select({{Entity::Kind::Instance, window}});
    h.use(ToolKind::Move);
    h.press(Key::Ctrl);
    h.click({500, 0, 300});
    h.move({1500, 0, 300});
    ASSERT_TRUE(h.type("1200"));
    ASSERT_TRUE(h.type("2x"));
    EXPECT_NEAR(h.area({10, 0, 10}), WALL - 3 * 800 * 1000, 1);
}

TEST(Openings, TheWallTakesItsWindowAlong)
{
    House h;
    const Id window = h.put("Window", {1000, 0, 900});
    h.use(ToolKind::PushPull);
    h.click({500, 0, 300});
    h.move({500, -300, 300});
    ASSERT_TRUE(h.type("500"));
    EXPECT_NEAR(h.instance(window).at.t.y, -500, 1e-6);
    EXPECT_NEAR(h.area({10, -500, 10}), WALL - 800 * 1000, 1);
    h.editor.undo();
    EXPECT_NEAR(h.instance(window).at.t.y, 0, 1e-6);
    // The whole house moved by its faces and edges.
    Selection all;
    for (const Id f : h.mesh().faces.ids())
        all.insert({Entity::Kind::Face, f});
    h.editor.document.select(all);
    h.use(ToolKind::Move);
    h.click({0, 0, 0});
    h.move({500, 0, 0});
    ASSERT_TRUE(h.type("<100,200,0>"));
    EXPECT_LT(distance(h.instance(window).at.t, {1100, 200, 900}), 1e-6);
    EXPECT_NEAR(h.area({110, 200, 10}), WALL - 800 * 1000, 1);
}

TEST(Openings, AThinWallIsOpenOnBothSides)
{
    for (const double thick : {80.0, 300.0})
    {
        House h;
        h.editor.document.begin("Wall");
        h.editor.document.mesh() = {};
        h.editor.document.mesh().addPath({{0, 0, 0}, {4000, 0, 0}, {4000, 0, 2500}, {0, 0, 2500}}, true);
        const Id front = *h.mesh().faces.ids().begin();
        const double out = h.mesh().faces[front].plane.normal.y;
        h.editor.document.mesh().pushPull(front, out > 0 ? thick : -thick, true);
        h.editor.document.commit();
        h.put("Window", {1000, 0, 900});
        EXPECT_NEAR(h.area({10, 0, 10}), WALL - 800 * 1000, 1);
        EXPECT_NEAR(h.area({10, thick, 10}), thick < 100 ? WALL - 800 * 1000 : WALL, 1);
    }
}

TEST(Openings, AWindowOfOnesOwn)
{
    House h;
    h.use(ToolKind::Rectangle);
    h.click({1000, 0, 1000});
    h.move({1800, 0, 1700});
    ASSERT_TRUE(h.type("800,700"));
    const Id pane = h.faceAt({1400, 0, 1300});
    ASSERT_NE(pane, h.faceAt({10, 0, 10}));
    h.use(ToolKind::PushPull);
    h.click({1400, 0, 1300});
    h.move({1400, 200, 1300});
    ASSERT_TRUE(h.type("100"));
    Selection chosen;
    for (const Id f : h.mesh().faces.ids())
        if (const Box b = h.mesh().faceBounds(f); b.size().x < 900 && b.size().z < 900 && b.size().y < 200)
        {
            chosen.insert({Entity::Kind::Face, f});
            for (const Id e : h.mesh().faceEdges(f))
                chosen.insert({Entity::Kind::Edge, e});
        }
    ASSERT_EQ(h.editor.document.model().root().instances.size(), 0U);
    h.editor.document.select(chosen);
    const Id made = commands::makeInstance(h.editor.document, Definition::Kind::Component, "Hole", "", false, Glue::Any, true);
    ASSERT_NE(made, NONE);
    EXPECT_TRUE(h.instance(made).glued);
    EXPECT_LT(distance(h.instance(made).at.t, {1000, 0, 1000}), 1e-6);
    EXPECT_LT(distance(h.instance(made).at.z, -Y_AXIS), 1e-9);
    // The hole that was drawn is the component's now.
    EXPECT_TRUE(h.mesh().problems().empty());
    EXPECT_NEAR(h.mesh().area(h.faceAt({10, 0, 10})), WALL, 1);
    EXPECT_NEAR(h.area({10, 0, 10}), WALL - 800 * 700, 1);
    h.editor.document.begin("Move");
    h.editor.document.active().instances[made].at.t.x = 2500;
    h.editor.document.commit();
    EXPECT_FALSE(h.isOpen({1400, 0, 1300}));
    EXPECT_TRUE(h.isOpen({2900, 0, 1300}));
    // Exploded, it leaves the opening in the wall itself.
    h.editor.document.select({{Entity::Kind::Instance, made}});
    commands::explode(h.editor.document);
    EXPECT_TRUE(h.mesh().problems().empty());
    EXPECT_NEAR(h.mesh().area(h.faceAt({10, 0, 10})), WALL - 800 * 700, 1);
    EXPECT_TRUE(h.isOpen({2900, 0, 1300}));
}

TEST(Openings, AWindowOfTheLibraryExploded)
{
    House h;
    const Id window = h.put("Window", {1000, 0, 900});
    h.editor.document.select({{Entity::Kind::Instance, window}});
    commands::explode(h.editor.document);
    EXPECT_TRUE(h.mesh().problems().empty());
    EXPECT_NEAR(h.mesh().area(h.faceAt({10, 0, 10})), WALL - 800 * 1000, 1);
}

TEST(Openings, GluingIsSetLater)
{
    House h;
    h.editor.document.select({});
    // A flat ring lying on the wall, made without any glue.
    h.editor.document.begin("Draw");
    Definition ring;
    ring.kind = Definition::Kind::Component;
    ring.name = "Ring";
    ring.mesh.addPath({{0, 0, 0}, {500, 0, 0}, {500, 500, 0}, {0, 500, 0}}, true);
    ring.mesh.addPath({{100, 100, 0}, {400, 100, 0}, {400, 400, 0}, {100, 400, 0}}, true);
    Instance one;
    one.definition = h.editor.document.change().definitions.add(std::make_shared<const Definition>(ring));
    one.at = frameOn({1000, 0, 1000}, -Y_AXIS);
    const Id i = h.editor.document.active().instances.add(one);
    h.editor.document.commit();
    EXPECT_NEAR(h.area({10, 0, 10}), WALL, 1);
    commands::setGluing(h.editor.document, Glue::Vertical, true, one.definition);
    EXPECT_TRUE(h.instance(i).glued);
    EXPECT_NEAR(h.area({10, 0, 10}), WALL - 500 * 500, 1); // the outer border counts
    commands::setGluing(h.editor.document, Glue::Vertical, false, one.definition);
    EXPECT_NEAR(h.area({10, 0, 10}), WALL, 1);
}

TEST(Openings, TheFileKeepsThem)
{
    House h;
    h.put("Window", {1000, 0, 900});
    const Model back = file::read(file::write({h.model(), {}, {}})).model;
    const Definition& root = back.root();
    ASSERT_EQ(root.instances.size(), 1U);
    const Instance& window = root.instances[*root.instances.ids().begin()];
    EXPECT_TRUE(window.glued);
    EXPECT_EQ(back.definition(window.definition).glue, Glue::Vertical);
    EXPECT_TRUE(back.definition(window.definition).cutsOpening);
    double all = 0;
    for (const Id f : root.mesh.faces.ids())
        all += root.mesh.area(f) - areaOf(back, root, f);
    EXPECT_NEAR(all, 800 * 1000, 1);
}

TEST(Openings, InATurnedAndScaledGroup)
{
    House h;
    h.editor.selectAll();
    const Id group = commands::makeInstance(h.editor.document, Definition::Kind::Group);
    h.editor.document.begin("Turn");
    h.editor.document.active().instances[group].at = Transform::rotation({}, Z_AXIS, 0.3) * Transform::scaling({}, {2, 2, 2});
    h.editor.document.commit();
    h.editor.document.open(group);
    const Transform at = h.editor.document.activeTransform();
    const Vec3 place = at.point({500, 0, 500});
    h.editor.zoomExtents();
    const Id window = h.put("Window", place);
    ASSERT_NE(window, NONE);
    EXPECT_TRUE(h.instance(window).glued);
    // It keeps its size in the model, which is half as much in the group.
    EXPECT_NEAR(h.area({10, 0, 10}), WALL - 400 * 500, 1);
}
