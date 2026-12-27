// SPDX-License-Identifier: MIT
#include "tools/Instructions.hpp"
#include "tools/Sentences.hpp"
#include "Hand.hpp"
#include "core/Commands.hpp"
#include "core/Edit.hpp"
#include "core/File.hpp"
#include "core/Image.hpp"
#include "core/Sun.hpp"

using namespace sketch;

namespace
{
    Id faceTowards(const Mesh& mesh, Vec3 normal)
    {
        for (const Id f : mesh.faces.ids())
            if (dot(mesh.faces[f].plane.normal, normal) > 0.999)
                return f;
        return NONE;
    }
}

TEST(Tools, DrawingARectangleOfLines)
{
    Hand hand;
    hand.use(ToolKind::Line);
    hand.click({0, 0, 0});
    EXPECT_EQ(hand.tip(), "Origin");
    hand.move({100, 1, 0});
    EXPECT_EQ(hand.tip(), "On Red Axis");
    EXPECT_TRUE(hand.type("120"));
    hand.move({120, 60, 0});
    EXPECT_EQ(hand.tip(), "On Green Axis");
    hand.click({120, 60, 0});
    // The corner across from the first one is offered from it.
    hand.move({0.5, 60, 0});
    EXPECT_EQ(hand.tip(), "On Red Axis, From Point");
    hand.click({0.5, 60, 0});
    EXPECT_EQ(hand.mesh().faces.size(), 0U);
    hand.click({0, 0, 0});
    ASSERT_EQ(hand.mesh().faces.size(), 1U);
    EXPECT_NEAR(hand.mesh().area(*hand.mesh().faces.ids().begin()), 120 * hand.mesh().position(hand.mesh().findVertex({0, 60, 0}, 3)).y, 1e-6);
    EXPECT_FALSE(hand.editor.tool().isBusy()) << "a face ends the line";
    for (int i = 0; i < 4; ++i)
        hand.editor.undo();
    EXPECT_TRUE(hand.mesh().empty());
}

TEST(Tools, LinesFromOtherPointsAreShown)
{
    const auto dotted = [](Hand& hand) {
        Overlay overlay;
        hand.editor.tool().draw(overlay);
        std::vector<Overlay::Line> all;
        for (const auto& line : overlay.lines)
            if (line.dotted)
                all.push_back(line);
        return all;
    };
    Hand hand;
    hand.box(100, 80, 60);
    hand.use(ToolKind::Line);
    hand.click({-60, -40, 0});
    // Nothing is offered from where the mouse has not been.
    hand.move({-50, 0, 60});
    EXPECT_TRUE(dotted(hand).empty());
    hand.move({0, 0, 60});
    EXPECT_EQ(hand.tip(), "Endpoint");
    // In the air beside the box, as high as its corner.
    hand.move({-50, 0, 60});
    EXPECT_EQ(hand.tip(), "On Red Axis from Point");
    auto lines = dotted(hand);
    ASSERT_EQ(lines.size(), 1U);
    EXPECT_NEAR(length(lines[0].a - Vec3{0, 0, 60}), 0, 1e-6);
    EXPECT_EQ(lines[0].color, colors::RED);
    EXPECT_NEAR(lines[0].b.y, 0, 1e-6);
    EXPECT_NEAR(lines[0].b.z, 60, 1e-6);
    // Upwards from the ground until it is as high as the corner, which is not beside it along an axis.
    hand.move({-60, -40, 60.3});
    EXPECT_EQ(hand.tip(), "On Blue Axis, Level with Point");
    lines = dotted(hand);
    ASSERT_EQ(lines.size(), 1U);
    EXPECT_NEAR(length(lines[0].b - Vec3{-60, -40, 60}), 0, 2);
    EXPECT_NEAR(lines[0].b.z, 60, 1e-6);
    // Who begins on the ground is not caught by a line in the air.
    hand.press(Key::Escape);
    hand.move({0, 0, 60});
    hand.click({-60, -40, 0});
    hand.move({-30, -90, 0});
    Overlay overlay;
    hand.editor.tool().draw(overlay);
    ASSERT_FALSE(overlay.lines.empty());
    EXPECT_NEAR(overlay.lines.back().a.z, 0, 1e-6);
    // Over a face that the line from the corner does not lie in: a point before the front of the box.
    hand.press(Key::Escape);
    hand.press(Key::Escape);
    hand.use(ToolKind::Line);
    hand.click({40, -60, 0});
    hand.move({100, 0, 60});
    hand.move({100, -25, 60});
    EXPECT_EQ(hand.tip(), "On Green Axis from Point");
    lines = dotted(hand);
    ASSERT_EQ(lines.size(), 1U);
    EXPECT_NEAR(length(lines[0].a - Vec3{100, 0, 60}), 0, 1e-6);
    EXPECT_NEAR(length(lines[0].b - Vec3{100, -25, 60}), 0, 0.5);
    // Where the lines from two points meet: one behind the other corner, one beside it.
    Hand third;
    third.use(ToolKind::Line);
    third.click({-70, -90, 0});
    third.click({-20, -90, 0});
    third.press(Key::Escape);
    third.click({60, 20, 0});
    third.click({60, 70, 0});
    third.press(Key::Escape);
    third.click({-55, 45, 0});
    third.move({-20, -90, 0});
    third.move({60, 20, 0});
    third.move({-20, 20, 0});
    EXPECT_EQ(third.tip(), "From Two Points");
    lines = dotted(third);
    ASSERT_EQ(lines.size(), 2U);
    for (const auto& line : lines)
        EXPECT_NEAR(length(line.b - Vec3{-20, 20, 0}), 0, 0.5);
    // The ends of an edge that the mouse only crossed count, too.
    Hand other;
    other.box(100, 80, 60);
    other.use(ToolKind::Line);
    other.click({-60, -40, 0});
    other.move({30, 0, 60});
    EXPECT_EQ(other.tip(), "On Edge");
    other.move({-50, 0, 60});
    EXPECT_EQ(other.tip(), "On Red Axis from Point");
}

TEST(Tools, FlatShapesAreNotCaughtInTheAir)
{
    // Round the whole neighborhood of the corner whose lines might catch.
    for (int i = 0; i < 40; ++i)
    {
        const Vec3 to{-20.0 - 3 * i, -30.0 - 2 * i, 0};
        Hand hand;
        hand.box(100, 80, 60);
        hand.use(ToolKind::Rectangle);
        hand.click({-160, 60, 0});
        hand.move({0, 0, 60});
        hand.move({0, 80, 60});
        hand.move(to);
        Overlay overlay;
        hand.editor.tool().draw(overlay);
        double off = 1e9;
        for (const auto& line : overlay.lines)
            if (!line.dotted)
                off = std::min(off, length(line.b - to));
        if (hand.tip() != "On Blue Axis") // upright, right over the first corner
        {
            EXPECT_LT(off, 12) << "rectangle " << i << ": " << hand.tip();
        }
        Hand other;
        other.box(100, 80, 60);
        other.use(ToolKind::Arc);
        other.click({-200, -20, 0});
        other.click({-20, -120, 0});
        other.move({0, 0, 60});
        other.move({0, 80, 60});
        other.move(to);
        overlay = {};
        other.editor.tool().draw(overlay);
        if (other.tip().find("Blue") == std::string::npos)
        {
            for (const auto& line : overlay.lines)
                EXPECT_NEAR(line.b.z, 0, 1e-6) << "arc " << i << ": " << other.tip();
        }
    }
}

TEST(Tools, ACircleTakesItsSizeFromAnotherPoint)
{
    Hand hand;
    hand.use(ToolKind::Line);
    hand.click({60, -20, 0});
    hand.click({90, -60, 0});
    hand.press(Key::Escape);
    hand.use(ToolKind::Circle);
    hand.click({-40, 30, 0});
    hand.move({60, -20, 0});
    hand.move({-10, -20.4, 0});
    EXPECT_EQ(hand.tip(), "On Red Axis from Point");
    Overlay overlay;
    hand.editor.tool().draw(overlay);
    ASSERT_TRUE(std::ranges::any_of(overlay.lines, [](const auto& line) { return line.dotted; }));
    hand.click({-10, -20.4, 0});
    EXPECT_NEAR(hand.mesh().curves[*hand.mesh().curves.ids().begin()].radius, std::hypot(30, 50), 0.6);
}

TEST(Tools, LocksOfTheLine)
{
    Hand hand;
    hand.use(ToolKind::Line);
    hand.click({0, 0, 0});
    hand.move({20, 10, 40});
    hand.press(Key::Up);
    EXPECT_EQ(hand.tip(), "On Blue Axis");
    EXPECT_TRUE(hand.type("2.5cm"));
    EXPECT_NE(hand.mesh().findVertex({0, 0, 25}), NONE);
    hand.press(Key::Escape);
    // Shift keeps the direction that is offered, and another point says how far.
    hand.click({0, 0, 0});
    hand.move({60, 0, 0});
    EXPECT_EQ(hand.tip(), "On Red Axis");
    hand.editor.key(Key::Shift, true, {.shift = true});
    hand.move({50, 80, 0}, {.shift = true});
    hand.editor.mouseDown(hand.at({50, 80, 0}), {.shift = true});
    hand.editor.mouseUp(hand.at({50, 80, 0}), {.shift = true});
    hand.editor.key(Key::Shift, false, {});
    EXPECT_EQ(hand.mesh().edges.size(), 2U);
    for (const Id e : hand.mesh().edges.ids())
    {
        const auto [a, b] = hand.mesh().ends(e);
        EXPECT_TRUE(parallel(b - a, X_AXIS) || parallel(b - a, Z_AXIS));
    }
    hand.press(Key::Escape);
    hand.click({0, 0, 0});
    EXPECT_TRUE(hand.type("[10, 20, 30]"));
    EXPECT_TRUE(hand.type("<1, 2, 3>"));
    EXPECT_NE(hand.mesh().findVertex({11, 22, 33}), NONE);
    EXPECT_FALSE(hand.type("nonsense"));
}

TEST(Tools, RectanglesWithTypedSizes)
{
    Hand hand;
    hand.use(ToolKind::Rectangle);
    hand.drag({0, 0, 0}, {70, 30, 0});
    ASSERT_EQ(hand.mesh().faces.size(), 1U);
    EXPECT_TRUE(hand.type("100, 40")) << "the one just drawn gets another size";
    ASSERT_EQ(hand.mesh().faces.size(), 1U);
    EXPECT_NEAR(hand.mesh().area(*hand.mesh().faces.ids().begin()), 4000, 1e-6);
    EXPECT_TRUE(hand.type(",50"));
    EXPECT_NEAR(hand.mesh().area(*hand.mesh().faces.ids().begin()), 5000, 1e-6);
    hand.editor.undo();
    EXPECT_TRUE(hand.mesh().empty()) << "all of it was one step";
    EXPECT_FALSE(hand.type("10,10"));
    // Upright, in the plane that the arrow key chooses.
    hand.press(Key::Left);
    hand.click({0, 0, 0});
    hand.move({50, 0, 60});
    EXPECT_TRUE(hand.type("50,60"));
    EXPECT_NE(hand.mesh().findVertex({50, 0, 60}), NONE);
}

TEST(Tools, ABoxAndAPieceOfItsTop)
{
    Hand hand;
    hand.box(100, 80, 50);
    // Not kept as a reference: every step has a mesh of its own.
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    EXPECT_NEAR(hand.mesh().volume(), 400000, 1e-3);
    EXPECT_GT(hand.mesh().bounds().high.z, 49.9) << "towards the viewer, up";
    // A line over the top, from the middle of one edge to the middle of the other.
    hand.use(ToolKind::Line);
    hand.move({50, 0, 50});
    EXPECT_EQ(hand.tip(), "Midpoint");
    hand.click({50, 0, 50});
    hand.move({50, 80, 50});
    EXPECT_EQ(hand.tip(), "Midpoint");
    hand.click({50, 80, 50});
    EXPECT_EQ(hand.mesh().faces.size(), 7U);
    hand.use(ToolKind::PushPull);
    hand.click({75, 40, 50});
    hand.move({75, 40, 65});
    EXPECT_EQ(hand.mesh().faces.size(), 8U) << "shown while the mouse moves";
    EXPECT_TRUE(hand.type("20"));
    EXPECT_NEAR(hand.mesh().volume(), 400000 + 50 * 80 * 20, 1e-3);
    EXPECT_TRUE(hand.type("30")) << "changed afterwards";
    EXPECT_NEAR(hand.mesh().volume(), 400000 + 50 * 80 * 30, 1e-3);
    // The same again on the other half, by a double click.
    hand.doubleClick({25, 40, 50});
    EXPECT_NEAR(hand.mesh().volume(), 100 * 80 * 80, 1e-3);
    EXPECT_TRUE(hand.mesh().problems().empty());
    hand.press(Key::Escape);
    hand.editor.undo();
    hand.editor.undo();
    EXPECT_NEAR(hand.mesh().volume(), 400000, 1e-3);
}

TEST(Tools, PushingThrough)
{
    Hand hand;
    hand.box(100, 80, 50);
    hand.use(ToolKind::Rectangle);
    hand.click({30, 30, 50});
    hand.move({60, 50, 50});
    EXPECT_TRUE(hand.type("30,20"));
    hand.use(ToolKind::PushPull);
    hand.click({45, 40, 50});
    hand.move({45, 40, 20});
    EXPECT_TRUE(hand.type("500"));
    EXPECT_FALSE(hand.messages.empty()) << "told that this is too far";
    EXPECT_NEAR(hand.mesh().volume(), 400000 - 30 * 20 * 50, 1e-3);
    EXPECT_TRUE(hand.mesh().isSolid());
    // Escape takes a push back.
    hand.click({10, 10, 50});
    hand.move({10, 10, 80});
    EXPECT_TRUE(hand.editor.document.isRunning());
    hand.press(Key::Escape);
    EXPECT_NEAR(hand.mesh().volume(), 400000 - 30 * 20 * 50, 1e-3);
}

TEST(Tools, ASlopedFaceIsNotPushedOutOfItsBody)
{
    Hand hand;
    hand.box(100, 80, 50);
    hand.use(ToolKind::Move);
    hand.click({100, 40, 50});
    hand.move({80, 40, 50});
    EXPECT_TRUE(hand.type("30"));
    const double before = hand.mesh().volume();
    EXPECT_NEAR(before, (100 + 70) / 2.0 * 50 * 80, 1e-3);
    hand.use(ToolKind::PushPull);
    hand.click({85, 40, 25});
    hand.move({60, 40, 10});
    hand.messages.clear();
    EXPECT_TRUE(hand.type("10"));
    EXPECT_FALSE(hand.messages.empty()) << "told that it cannot go there";
    EXPECT_NEAR(hand.mesh().volume(), before, 1e-3);
    // Outwards it goes.
    hand.click({85, 40, 25});
    hand.move({110, 40, 40});
    EXPECT_TRUE(hand.type("10"));
    EXPECT_NEAR(hand.mesh().volume(), before + std::hypot(30, 50) * 80 * 10, 1e-3);
    EXPECT_TRUE(hand.mesh().isSolid());
}

TEST(Tools, Selecting)
{
    Hand hand;
    hand.box(100, 80, 50);
    hand.use(ToolKind::Select);
    Document& document = hand.editor.document;
    hand.click({50, 40, 50});
    EXPECT_EQ(document.selected(Entity::Kind::Face), std::set<Id>{faceTowards(hand.mesh(), Z_AXIS)});
    hand.click({50, 0, 50}, {.shift = true});
    EXPECT_EQ(document.selection().size(), 2U);
    hand.click({50, 0, 50}, {.shift = true});
    EXPECT_EQ(document.selection().size(), 1U);
    hand.doubleClick({50, 40, 50});
    EXPECT_EQ(document.selection().size(), 5U) << "with its edges";
    hand.doubleClick({50, 40, 50}, 3);
    EXPECT_EQ(document.selection().size(), 18U) << "all that hangs together";
    hand.press(Key::Escape);
    EXPECT_TRUE(document.selection().empty());
    // From left to right what is inside, from right to left what is touched.
    const Vec2 a = hand.at({0, 0, 50}) - Vec2{8, 8}, b = a + Vec2{16, 16};
    const auto window = [&](Vec2 from, Vec2 to) {
        hand.editor.mouseDown(from, {});
        hand.editor.mouseMove(to, {});
        hand.editor.mouseUp(to, {});
        return document.selection().size();
    };
    EXPECT_EQ(window(a, b), 0U);
    EXPECT_EQ(window(b, a), 6U) << "three edges and three faces meet in a corner";
    EXPECT_EQ(window({0, 0}, {1000, 800}), 18U);
    hand.editor.deleteSelection();
    EXPECT_TRUE(hand.mesh().empty());
    hand.editor.undo();
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
}

TEST(Tools, Erasing)
{
    Hand hand;
    hand.box(100, 80, 50);
    hand.use(ToolKind::Eraser);
    hand.click({50, 0, 50});
    EXPECT_EQ(hand.mesh().faces.size(), 4U);
    EXPECT_EQ(hand.mesh().edges.size(), 11U);
    // Over two edges in one movement.
    hand.editor.undo();
    hand.drag({103, 40, 50}, {100, -5, 25});
    EXPECT_LT(hand.mesh().edges.size(), 12U);
    hand.editor.undo();
    hand.click({50, 0, 50}, {.shift = true});
    EXPECT_EQ(hand.mesh().edges.size(), 12U);
    int hidden = 0;
    for (const Id e : hand.mesh().edges.ids())
        hidden += hand.mesh().edges[e].hidden ? 1 : 0;
    EXPECT_EQ(hidden, 1);
    hand.editor.undo();
    hand.click({50, 0, 50}, {.ctrl = true});
    hand.use(ToolKind::Select);
    hand.click({50, 40, 50});
    EXPECT_EQ(hand.editor.document.selected(Entity::Kind::Face).size(), 2U) << "a softened edge makes one surface of two faces";
    // It cannot be seen, but the tool that shows it again finds it; one that nobody sees from here stays.
    const auto soft = [&hand] { return std::ranges::count_if(hand.mesh().edges.ids().list(), [&](Id e) { return hand.mesh().edges[e].soft; }); };
    hand.use(ToolKind::Eraser);
    hand.click({50, 0, 50});
    EXPECT_EQ(soft(), 1) << "erasing passes over it";
    hand.click({50, 0, 50}, {.shift = true, .ctrl = true});
    EXPECT_EQ(soft(), 0);
}

TEST(Tools, CirclesAndPolygons)
{
    Hand hand;
    hand.use(ToolKind::Circle);
    EXPECT_TRUE(hand.type("12"));
    hand.click({0, 0, 0});
    hand.move({40, 0, 0});
    EXPECT_TRUE(hand.type("50"));
    EXPECT_EQ(hand.mesh().edges.size(), 12U);
    ASSERT_EQ(hand.mesh().curves.size(), 1U);
    EXPECT_TRUE(hand.type("36s"));
    EXPECT_EQ(hand.mesh().edges.size(), 36U);
    EXPECT_TRUE(hand.type("80"));
    EXPECT_NEAR(hand.mesh().bounds().high.x, 80, 0.5);
    hand.use(ToolKind::PushPull);
    hand.click({0, 0, 0});
    hand.move({0, 0, 20});
    EXPECT_TRUE(hand.type("60"));
    EXPECT_EQ(hand.mesh().faces.size(), 38U);
    // One click takes the whole mantle, and one of its pieces cannot be pulled.
    hand.use(ToolKind::Select);
    const Vec3 side = normalized(Vec3{600, -900, 0}) * 79.7 + Vec3{0, 0, 30};
    hand.click(side);
    EXPECT_EQ(hand.editor.document.selected(Entity::Kind::Face).size(), 36U);
    hand.use(ToolKind::PushPull);
    hand.messages.clear();
    hand.click(side);
    EXPECT_FALSE(hand.editor.document.isRunning());
    EXPECT_EQ(hand.messages.size(), 1U);
    hand.use(ToolKind::Line);
    hand.move({0.3, 0.3, 60});
    EXPECT_EQ(hand.tip(), "Center");
}

TEST(Tools, Arcs)
{
    Hand hand;
    hand.use(ToolKind::Arc);
    hand.click({0, 0, 0});
    hand.move({80, 0, 0});
    EXPECT_TRUE(hand.type("100"));
    hand.move({50, 20, 0});
    EXPECT_TRUE(hand.type("50"));
    EXPECT_EQ(hand.mesh().edges.size(), 12U);
    for (const Id v : hand.mesh().vertices.ids())
        EXPECT_NEAR(distance(hand.mesh().position(v), {50, 0, 0}), 50, 1e-6);
    EXPECT_TRUE(hand.type("100r"));
    EXPECT_TRUE(hand.type("5s"));
    EXPECT_EQ(hand.mesh().edges.size(), 5U);
    EXPECT_NEAR(hand.mesh().curves[*hand.mesh().curves.ids().begin()].radius, 100, 1e-6);
    // Closed by a line it is a face.
    hand.use(ToolKind::Line);
    hand.click({0, 0, 0});
    hand.click({100, 0, 0});
    EXPECT_EQ(hand.mesh().faces.size(), 1U);
}

TEST(Tools, ArcsStandUpWhereTheMouseGoesUp)
{
    Hand hand;
    hand.use(ToolKind::Arc);
    hand.click({0, 0, 0});
    hand.click({100, 40, 0});
    hand.move({50, 20, 30});
    EXPECT_EQ(hand.tip(), "On Blue Axis");
    hand.click({50, 20, 30});
    ASSERT_EQ(hand.mesh().edges.size(), 12U);
    EXPECT_NEAR(hand.mesh().bounds().high.z, 30, 0.5);
    // Beside the chord on the ground it stays there.
    hand.click({200, 0, 0});
    hand.click({240, 100, 0});
    hand.move({245, 40, 0});
    hand.click({245, 40, 0});
    EXPECT_EQ(hand.mesh().edges.size(), 24U);
    int flat = 0;
    for (const Id e : hand.mesh().edges.ids())
        flat += std::abs(hand.mesh().position(hand.mesh().edges[e].a).z) < 1e-6 && std::abs(hand.mesh().position(hand.mesh().edges[e].b).z) < 1e-6 ? 1 : 0;
    EXPECT_EQ(flat, 12);
}

TEST(Tools, TheBeginningStaysMarked)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Line);
    hand.click({0, 0, 80});
    hand.move({100, 50, 80});
    const auto dots = hand.editor.overlay().dots;
    ASSERT_EQ(dots.size(), 2U);
    EXPECT_TRUE(same(dots[0].at, {0, 0, 80}));
}

TEST(PushPull, TheFaceStaysMarkedWhileItMoves)
{
    Hand hand;
    hand.box(100, 80, 60);
    hand.use(ToolKind::PushPull);
    hand.move({50, 40, 60});
    EXPECT_EQ(hand.editor.overlay().hovered.size(), 1U);
    hand.click({50, 40, 60});
    hand.editor.mouseMove(hand.at({50, 40, 100}), {});
    const auto marked = hand.editor.overlay().hovered;
    ASSERT_EQ(marked.size(), 1U);
    ASSERT_TRUE(hand.mesh().faces.has(marked.begin()->id));
    EXPECT_GT(hand.mesh().faces[marked.begin()->id].plane.offset, 70);
}

TEST(Tools, Freehand)
{
    Hand hand;
    hand.use(ToolKind::Freehand);
    hand.editor.mouseDown(hand.at({100, 0, 0}), {});
    for (int i = 1; i <= 60; ++i)
        hand.editor.mouseMove(hand.at({100 * std::cos(i * std::numbers::pi / 30), 100 * std::sin(i * std::numbers::pi / 30), 0}), {});
    hand.editor.mouseUp(hand.at({100, 0, 0}), {});
    EXPECT_EQ(hand.mesh().faces.size(), 1U);
    EXPECT_LT(hand.mesh().edges.size(), 60U);
    EXPECT_TRUE(hand.mesh().problems().empty());
}

TEST(Tools, TheView)
{
    Hand hand;
    hand.box(100, 80, 50);
    Editor& editor = hand.editor;
    const Camera before = editor.camera();
    editor.zoomExtents();
    for (const Vec3 corner : hand.mesh().bounds().corners())
    {
        const Vec2 p = hand.at(corner);
        EXPECT_TRUE(p.x > 0 && p.y > 0 && p.x < 1000 && p.y < 800);
    }
    EXPECT_GT(length(hand.at({0, 0, 0}) - hand.at({100, 80, 50})), 200);
    editor.previousView();
    EXPECT_EQ(editor.camera(), before);
    editor.nextView();
    EXPECT_NE(editor.camera(), before);
    // What is under the mouse stays there while the wheel turns.
    const Vec2 corner = hand.at({100, 0, 50});
    const Vec2 inside = hand.at({80, 20, 50});
    editor.wheel(1, inside);
    EXPECT_LT(length(hand.at({80, 20, 50}) - inside), 0.5);
    EXPECT_GT(length(hand.at({100, 0, 50}) - inside), length(corner - inside));
    // Turning keeps up up, also with the middle button held.
    editor.middleDown({500, 400}, {});
    editor.mouseMove({700, 100}, {});
    editor.mouseMove({700, 900}, {});
    editor.mouseMove({100, 300}, {});
    editor.middleUp({100, 300});
    EXPECT_GE(editor.camera().upward().z, 0);
    for (const auto view : {StandardView::Top, StandardView::Bottom, StandardView::Front, StandardView::Back, StandardView::Left, StandardView::Right, StandardView::Iso})
    {
        editor.look(view);
        const Vec2 middle = hand.at({50, 40, 25});
        EXPECT_NEAR(middle.x, 500, 150);
        EXPECT_NEAR(middle.y, 400, 150);
        EXPECT_TRUE(editor.view().faceAt({500, 400})) << static_cast<int>(view);
    }
    editor.look(StandardView::Front);
    EXPECT_LT(hand.at({0, 0, 0}).x, hand.at({100, 0, 0}).x);
    EXPECT_GT(hand.at({0, 0, 0}).y, hand.at({0, 0, 50}).y);
    editor.look(StandardView::Top);
    EXPECT_LT(hand.at({0, 0, 50}).x, hand.at({100, 0, 50}).x);
    EXPECT_GT(hand.at({0, 0, 50}).y, hand.at({0, 80, 50}).y);
    // The same work without perspective.
    editor.setPerspective(false);
    editor.look(StandardView::Iso);
    hand.use(ToolKind::PushPull);
    hand.click({50, 40, 50});
    hand.move({50, 40, 60});
    EXPECT_TRUE(hand.type("10"));
    EXPECT_NEAR(hand.mesh().volume(), 100 * 80 * 60, 1e-3);
}

TEST(Tools, AToolForAMoment)
{
    Hand hand;
    hand.use(ToolKind::Line);
    hand.click({0, 0, 0});
    hand.editor.useTemporarily(ToolKind::Orbit);
    EXPECT_EQ(hand.editor.baseToolKind(), ToolKind::Line);
    hand.drag({0, 0, 0}, {50, 50, 0});
    hand.editor.finishTemporary();
    EXPECT_TRUE(hand.editor.tool().isBusy()) << "the line goes on";
    hand.move({80, 0, 0});
    EXPECT_TRUE(hand.type("70"));
    EXPECT_EQ(hand.mesh().edges.size(), 1U);
}

TEST(Tools, WorkingInAGroup)
{
    Hand hand;
    Document& document = hand.editor.document;
    document.begin("Group");
    auto inner = std::make_shared<Definition>();
    inner->kind = Definition::Kind::Group;
    inner->mesh.addPath({{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}}, true);
    Instance instance;
    instance.definition = document.change().definitions.add(inner);
    instance.at = Transform::translation({50, 50, 0}) * Transform::rotation({}, Z_AXIS, 0.5) * Transform::scaling({}, {2, 2, 2});
    const Id i = document.active().instances.add(instance);
    document.commit();
    const Vec3 middle = instance.at.point({50, 50, 0});
    hand.use(ToolKind::Select);
    hand.click(middle);
    EXPECT_EQ(document.selection(), (Selection{{Entity::Kind::Instance, i}}));
    hand.doubleClick(middle);
    ASSERT_EQ(document.path().size(), 1U);
    hand.use(ToolKind::PushPull);
    hand.click(middle);
    hand.move(middle + Vec3{0, 0, 30});
    EXPECT_TRUE(hand.type("60"));
    EXPECT_NEAR(hand.mesh().volume(), 100 * 100 * 30, 1e-3) << "60 mm in the model are 30 in a group twice its size";
    // Drawing outside sticks to nothing of the group.
    hand.use(ToolKind::Select);
    hand.click({-300, 0, 0});
    EXPECT_TRUE(document.path().empty());
    hand.use(ToolKind::Line);
    hand.click(instance.at.point({0, 0, 30}));
    hand.click(instance.at.point({100, 0, 30}));
    EXPECT_EQ(document.model().root().mesh.edges.size(), 1U);
    EXPECT_EQ(document.model().definition(instance.definition).mesh.faces.size(), 6U);
}

TEST(Tools, Walking)
{
    Hand hand;
    hand.use(ToolKind::PositionCamera);
    hand.click({50, 50, 0});
    EXPECT_NEAR(hand.editor.camera().eye.z, 1680, 1);
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::LookAround);
    EXPECT_NEAR(hand.editor.camera().forward().z, 0, 1e-9);
}

TEST(Move, TheFacesAroundStayFlatUnlessAltIsPressed)
{
    Hand hand;
    hand.box(400, 300, 200);
    hand.use(ToolKind::Rectangle);
    hand.click({100, 100, 200});
    hand.click({300, 200, 200});
    ASSERT_EQ(hand.mesh().faces.size(), 7U);
    hand.use(ToolKind::Select);
    hand.click({200, 150, 200});
    const auto highest = [&] { return hand.mesh().bounds().high.z; };

    // Within the top it goes anywhere, but not out of it.
    hand.use(ToolKind::Move);
    hand.click({200, 150, 200});
    hand.move({200, 150, 400});
    EXPECT_NEAR(highest(), 200, 1e-6);
    EXPECT_EQ(hand.mesh().faces.size(), 7U);
    hand.press(Key::Alt);
    EXPECT_GT(highest(), 300);
    hand.press(Key::Alt);
    EXPECT_NEAR(highest(), 200, 1e-6);
    // An arrow key says where to: then they fold.
    hand.press(Key::Up);
    EXPECT_GT(highest(), 300);
    hand.click({200, 150, 400});
    EXPECT_GT(hand.mesh().faces.size(), 7U);
    EXPECT_TRUE(hand.mesh().problems().empty());
    hand.editor.document.undo();

    // Alt was for one movement only.
    hand.click({200, 150, 200});
    hand.move({200, 150, 400});
    EXPECT_NEAR(highest(), 200, 1e-6);
    hand.press(Key::Escape);
}

TEST(Move, AnEdgeGoesWhereItsFacesStayFlat)
{
    Hand hand;
    hand.box(400, 300, 200);
    hand.use(ToolKind::Move);
    // Up and sideways, but not along itself.
    hand.click({400, 150, 200});
    hand.click({450, 250, 260});
    const Box box = hand.mesh().bounds();
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    EXPECT_NEAR(box.low.y, 0, 1e-6);
    EXPECT_NEAR(box.high.y, 300, 1e-6);
    EXPECT_GT(box.high.x, 401);
    EXPECT_TRUE(hand.mesh().problems().empty());
}

TEST(Move, WhereNothingStaysFlatTheyFoldAtOnce)
{
    Hand hand;
    hand.box(400, 300, 200);
    hand.use(ToolKind::Line);
    hand.click({400, 0, 200});
    hand.click({250, 150, 200});
    hand.press(Key::Escape);
    hand.use(ToolKind::Select);
    hand.click({325, 75, 200});
    ASSERT_EQ(hand.editor.document.selected(Entity::Kind::Edge).size(), 1U);
    EXPECT_EQ(bendingDirections(hand.mesh(), hand.editor.document.selection()).size(), 3U);
    hand.use(ToolKind::Move);
    hand.click({400, 0, 200});
    hand.press(Key::Up);
    hand.move({400, 0, 300});
    ASSERT_TRUE(hand.type("50"));
    EXPECT_NEAR(hand.mesh().bounds().high.z, 250, 1e-6);
    EXPECT_GT(hand.mesh().faces.size(), 6U);
    EXPECT_TRUE(hand.mesh().problems().empty());
}

TEST(Tools, WhatIsDoneOnceGivesTheToolBeforeBack)
{
    Hand hand;
    hand.box(400, 300, 200);
    hand.use(ToolKind::PushPull);
    hand.use(ToolKind::SectionPlane);
    hand.click({200, 150, 200});
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::PushPull);
    hand.editor.document.undo();
    // From one such tool to the other: it is still the one before both.
    hand.use(ToolKind::SectionPlane);
    hand.use(ToolKind::Axes);
    hand.click({400, 0, 200});
    hand.click({400, 300, 200});
    hand.click({0, 0, 200});
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::PushPull);
}

TEST(Tools, WhatWasPastedCanBeMovedAtOnce)
{
    Hand hand;
    hand.box(400, 300, 200);
    hand.use(ToolKind::Select);
    hand.click({200, 150, 200});
    hand.editor.copySelection();
    hand.use(ToolKind::PushPull);
    hand.editor.paste();
    const Selection before = hand.editor.document.selection();
    hand.move({900, 0, 0});
    EXPECT_EQ(hand.mesh().faces.size(), 7U);
    EXPECT_EQ(hand.editor.document.selection(), before) << "what is still in the hand is not selected";
    hand.click({900, 0, 0});
    EXPECT_NE(hand.editor.document.selection(), before);
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::Move);
    EXPECT_EQ(hand.editor.document.selected(Entity::Kind::Face).size(), 1U);
    EXPECT_EQ(hand.mesh().faces.size(), 7U);
}

TEST(Tools, ADoubleClickBringsAPlaceToTheMiddle)
{
    Hand hand;
    hand.box(400, 300, 200);
    Editor& editor = hand.editor;
    const Vec3 corner{400, 0, 200};
    const Camera before = editor.camera();
    for (const ToolKind kind : {ToolKind::Orbit, ToolKind::Pan, ToolKind::Zoom, ToolKind::Select})
    {
        editor.setCamera(before);
        ASSERT_GT(length(hand.at(corner) - editor.size() * 0.5), 5);
        hand.use(kind);
        if (kind == ToolKind::Select) // the middle button does it with every tool
        {
            const Vec2 at = hand.at(corner);
            editor.middleDown(at, {});
            editor.middleUp(at);
            editor.middleDown(at, {}, 2);
            editor.middleUp(at);
        }
        else
            hand.doubleClick(corner);
        EXPECT_LT(length(hand.at(corner) - editor.size() * 0.5), 1);
        EXPECT_LT(distance(editor.camera().forward(), before.forward()), 1e-9);
    }
}

TEST(Tools, TheEyeIsWhereDraggingBegins)
{
    Hand hand;
    hand.box(400, 300, 200);
    hand.use(ToolKind::PositionCamera);
    hand.drag({400, 0, 200}, {0, 300, 200});
    EXPECT_NEAR(distance(hand.editor.camera().eye, {400, 0, 200}), 0, 1e-6) << "the corner, not a man above it";
    EXPECT_NEAR(distance(hand.editor.camera().forward(), normalized(Vec3{-400, 300, 0})), 0, 1e-6);
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::LookAround);
}

TEST(PushPull, WhatWasSelectedStaysSelected)
{
    Hand hand;
    hand.box(100, 80, 60);
    hand.use(ToolKind::Select);
    hand.click({50, 40, 60});
    ASSERT_EQ(hand.editor.document.selection().size(), 1U);
    hand.use(ToolKind::PushPull);
    hand.click({50, 40, 60});
    ASSERT_TRUE(hand.type("40"));
    EXPECT_NEAR(hand.mesh().volume(), 800000, 1e-3);
    const auto after = hand.editor.document.selected(Entity::Kind::Face);
    ASSERT_EQ(after.size(), 1U);
    EXPECT_NEAR(hand.mesh().faces[*after.begin()].plane.offset, 100, 1e-6) << "the face where it has got to";
}

TEST(Section, OnAFaceTakesTheFaceAway)
{
    Hand hand;
    hand.box(200, 100, 80);
    const Vec2 pixel = hand.at({100, 0, 40});
    const auto before = hand.editor.view().faceAt(pixel);
    ASSERT_TRUE(before);
    EXPECT_NEAR(before->point.y, 0, 1e-6);
    hand.use(ToolKind::SectionPlane);
    hand.click({100, 0, 40});
    ASSERT_EQ(hand.editor.document.activeContent().sections.size(), 1U);
    const auto after = hand.editor.view().faceAt(pixel);
    ASSERT_TRUE(after) << "one looks into the box";
    EXPECT_GT(after->point.y, 1);
}

TEST(MoveTool, TurnsAGroupByTheCrossesOnItsSides)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Group, "");
    hand.editor.selectNone();
    const Id group = *document.activeContent().instances.ids().begin();
    hand.use(ToolKind::Move);
    // On the top, beside its right end.
    hand.move({120, 50, 80});
    hand.click({180, 50, 80});
    EXPECT_EQ(hand.editor.tool().measureLabel(), "Angle");
    hand.move({100, 200, 80});
    ASSERT_TRUE(hand.type("90"));
    const Transform at = document.activeContent().instances[group].at;
    EXPECT_TRUE(same(at.point({100, 50, 80}), {100, 50, 80}));
    EXPECT_TRUE(same(at.point({200, 50, 80}), {100, 150, 80}));
    EXPECT_TRUE(document.selection().empty());
    // Another number instead, and it can be taken back as one step.
    ASSERT_TRUE(hand.type("30"));
    EXPECT_NEAR(document.activeContent().instances[group].at.vector(X_AXIS).x, std::cos(std::numbers::pi / 6), 1e-9);
    hand.editor.undo();
    EXPECT_TRUE(document.activeContent().instances[group].at.isIdentity());
    // Elsewhere on the group it is moved as ever.
    hand.click({120, 60, 80});
    hand.move({160, 60, 80});
    ASSERT_TRUE(hand.type("50"));
    EXPECT_NEAR(document.activeContent().instances[group].at.t.x, 50, 1e-6);
}

TEST(MoveTool, ShowsWhatAClickWouldTake)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Move);
    hand.move({100, 0, 40});
    EXPECT_EQ(hand.editor.overlay().hovered.size(), 1U);
    EXPECT_TRUE(hand.editor.document.selection().empty());
    hand.editor.selectAll();
    commands::makeInstance(hand.editor.document, Definition::Kind::Group);
    hand.editor.document.clearSelection();
    hand.move({100, 0, 40});
    ASSERT_EQ(hand.editor.overlay().hovered.size(), 1U);
    EXPECT_EQ(hand.editor.overlay().hovered.begin()->kind, Entity::Kind::Instance);
    EXPECT_EQ(hand.tip(), "On Face in Group");
    const Id group = *hand.editor.document.activeContent().instances.ids().begin();
    hand.editor.document.open(group);
    hand.move({100, 0, 40});
    EXPECT_EQ(hand.tip(), "On Face");
    hand.editor.document.closeAll();
    hand.move({900, 900, 0});
    EXPECT_TRUE(hand.editor.overlay().hovered.empty());
}

TEST(View, TurnsShadowsToTheSun)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Component, "Tree", "", true);
    const auto seen = [&] {
        Place found;
        walk(document, hand.editor.camera(), {}, [&](const Place& place) {
            if (place.definition != Model::ROOT)
                found = place;
        });
        return found;
    };
    EXPECT_FALSE(seen().turnedToSun); // no shadows, no sun
    commands::change(document, "Shadows", [](Model& model) { model.shadows.shown = true; });
    const Vec3 sun = sunDirection(document.model().shadows);
    ASSERT_GT(sun.z, 0);
    const Place there = seen();
    EXPECT_TRUE(there.turnedToSun);
    EXPECT_NEAR(dot(normalized(-there.shadow.y), normalized(Vec3{sun.x, sun.y, 0})), 1, 1e-9);
    EXPECT_GT(distance(there.shadow.y, there.world.y), 0.01);
    const Id tree = document.activeContent().instances[*document.activeContent().instances.ids().begin()].definition;
    document.begin("Edit");
    document.edit(tree).shadowsFaceSun = false;
    document.commit();
    EXPECT_FALSE(seen().turnedToSun);
    EXPECT_EQ(seen().shadow.y, seen().world.y);
    EXPECT_FALSE(file::read(file::write({document.model(), {}, {}})).model.definition(tree).shadowsFaceSun);
}

TEST(View, KnowsWhatCastsAndReceivesShadows)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    const Id top = faceTowards(hand.mesh(), Z_AXIS);
    document.select({{Entity::Kind::Face, top}});
    commands::setReceivesShadows(document, false);
    EXPECT_FALSE(hand.mesh().faces[top].look.receivesShadows);
    EXPECT_TRUE(hand.mesh().faces[top].look.castsShadows);
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Group);
    commands::setCastsShadows(document, false);
    // What is in it does not cast shadows either.
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Group);
    const Model read = file::read(file::write({document.model(), {}, {}})).model;
    document.replace(read);
    int seen = 0;
    walk(document, hand.editor.camera(), {}, [&](const Place& place) {
        if (document.model().definition(place.definition).mesh.empty())
            return;
        ++seen;
        EXPECT_FALSE(place.castsShadows);
        EXPECT_TRUE(place.receivesShadows);
        const Mesh& mesh = document.model().definition(place.definition).mesh;
        EXPECT_FALSE(mesh.faces[faceTowards(mesh, Z_AXIS)].look.receivesShadows);
    });
    EXPECT_EQ(seen, 1);
}

TEST(Instructions, ThereAreSomeForEachTool)
{
    for (int i = 0; i <= static_cast<int>(ToolKind::Divide); ++i)
    {
        const auto kind = static_cast<ToolKind>(i);
        SCOPED_TRACE(nameOf(kind));
        const Instructions& how = instructionsFor(kind);
        EXPECT_FALSE(how.what.empty());
        EXPECT_FALSE(how.steps.empty());
    }
}

TEST(Units, WhatIsDrawnByHandIsRounded)
{
    Hand hand;
    Document& document = hand.editor.document;
    document.adjust([](Model& m) { m.units.lengthStep = 10; });
    hand.use(ToolKind::Rectangle);
    hand.click({103, 104, 0});
    hand.click({103 + 123, 104 + 87, 0});
    ASSERT_EQ(hand.mesh().faces.size(), 1U);
    Box box = document.model().bounds(Model::ROOT);
    EXPECT_NEAR(box.size().x, 120, 1e-6);
    EXPECT_NEAR(box.size().y, 90, 1e-6);
    EXPECT_NEAR(box.low.x, 103, 1e-6) << "where it begins is not rounded";
    hand.use(ToolKind::PushPull);
    hand.click({160, 150, 0});
    hand.click({160, 150, 47});
    box = document.model().bounds(Model::ROOT);
    EXPECT_NEAR(box.size().z, 50, 1e-6);
    // A corner says more than the step.
    hand.use(ToolKind::Line);
    hand.click({400, 60, 0});
    hand.click({223, 104, 0});
    hand.press(Key::Escape);
    EXPECT_EQ(hand.mesh().edges.size(), 13U);
    double longest = 0;
    for (const Id e : hand.mesh().edges.ids())
    {
        const auto [a, b] = hand.mesh().ends(e);
        longest = std::max(longest, distance(a, b));
    }
    EXPECT_NEAR(longest, std::hypot(177, 44), 1e-6);
    // Along an edge it is rounded, too.
    hand.use(ToolKind::Line);
    hand.click({103, 104, 50});
    hand.click({103 + 46, 104, 50});
    hand.press(Key::Escape);
    bool found = false;
    for (const Id v : hand.mesh().vertices.ids())
        found = found || distance(hand.mesh().position(v), {153, 104, 50}) < 1e-6;
    EXPECT_TRUE(found);
    EXPECT_TRUE(hand.mesh().problems().empty());
}

TEST(Units, AreKeptWithTheirSteps)
{
    file::Contents contents;
    contents.model.units = usualUnits(Units::Length::Meters);
    contents.model.units.lengthStep = precisionOf(contents.model.units);
    contents.model.units.angleStep = 0;
    contents.model.units.showsUnit = false;
    EXPECT_DOUBLE_EQ(contents.model.units.lengthStep, 1);
    EXPECT_EQ(formatLength(2500, contents.model.units), "2.500");
    EXPECT_EQ(file::read(file::write(contents)).model.units, contents.model.units);
}

TEST(Habits, LinesByDraggingOrByClicking)
{
    Hand hand;
    using Lines = Editor::Habits::Lines;
    hand.editor.habits.lines = Lines::Click;
    hand.use(ToolKind::Line);
    hand.drag({0, 0, 0}, {100, 0, 0});
    EXPECT_TRUE(hand.mesh().edges.empty()) << "it only began the line";
    hand.click({100, 0, 0});
    EXPECT_EQ(hand.mesh().edges.size(), 1U);
    EXPECT_TRUE(hand.editor.tool().isBusy()) << "the next one goes on from there";
    hand.press(Key::Escape);
    hand.editor.habits.lines = Lines::Drag;
    hand.click({0, 100, 0});
    EXPECT_FALSE(hand.editor.tool().isBusy());
    hand.drag({0, 100, 0}, {100, 100, 0});
    EXPECT_EQ(hand.mesh().edges.size(), 2U);
    EXPECT_FALSE(hand.editor.tool().isBusy());
    hand.editor.habits = {};
    hand.editor.habits.goOn = false;
    hand.click({0, 200, 0});
    hand.click({100, 200, 0});
    EXPECT_EQ(hand.mesh().edges.size(), 3U);
    EXPECT_FALSE(hand.editor.tool().isBusy());
}

TEST(Habits, PushPullTakesTheSelectedFace)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Select);
    hand.click({100, 50, 80});
    hand.use(ToolKind::PushPull);
    hand.click({100, 0, 40}); // on the front
    hand.move({100, 0, 70});
    EXPECT_TRUE(hand.type("20"));
    EXPECT_TRUE(same(hand.mesh().bounds().high, {200, 100, 100}, 1e-6));
    hand.editor.habits.pushSelected = false;
    hand.use(ToolKind::PushPull);
    hand.click({100, 0, 40});
    hand.move({100, -30, 40});
    EXPECT_TRUE(hand.type("30"));
    EXPECT_NEAR(hand.mesh().bounds().low.y, -30, 1e-6);
}

TEST(Habits, CrosshairsAndTheWheel)
{
    Hand hand;
    hand.use(ToolKind::Rectangle);
    hand.move({100, 50, 0});
    const auto endless = [&] { return std::ranges::count_if(hand.editor.overlay().lines, [](const auto& line) { return line.endless; }); };
    EXPECT_EQ(endless(), 0);
    hand.editor.habits.crosshairs = true;
    EXPECT_EQ(endless(), 3);
    hand.use(ToolKind::Move);
    hand.move({100, 50, 0});
    EXPECT_EQ(endless(), 0) << "only while drawing";
    const Vec3 before = hand.editor.camera().eye;
    hand.editor.wheel(1, {500, 400});
    const double nearer = length(hand.editor.camera().eye);
    EXPECT_LT(nearer, length(before));
    hand.editor.habits.wheelTurned = true;
    hand.editor.wheel(1, {500, 400});
    EXPECT_GT(length(hand.editor.camera().eye), nearer);
}

namespace
{
    /// Three by two pixels, not all alike.
    Bytes smallPicture()
    {
        Image image{3, 2, {}};
        for (int i = 0; i < 6; ++i)
            image.rgba.insert(image.rgba.end(), {static_cast<std::uint8_t>(40 * i), 100, 50, 255});
        return encodePng(image);
    }
}

TEST(Pictures, OneIsPutIntoTheModel)
{
    Hand hand;
    Document& document = hand.editor.document;
    EXPECT_THROW(hand.editor.placePicture("none.png", {1, 2, 3}, false), std::runtime_error);
    hand.editor.placePicture("small.png", smallPicture(), false);
    hand.move({0, 0, 0});
    EXPECT_EQ(document.activeContent().instances.size(), 1U) << "it is seen before it is put down";
    hand.click({0, 0, 0});
    hand.move({300, 100, 0});
    hand.click({300, 100, 0});
    ASSERT_EQ(document.activeContent().instances.size(), 1U);
    EXPECT_FALSE(document.isRunning());
    const Id id = *document.activeContent().instances.ids().begin();
    const Instance one = document.activeContent().instances[id];
    const Definition& picture = document.model().definition(one.definition);
    EXPECT_TRUE(picture.isPicture);
    EXPECT_EQ(one.name, "small");
    const Box box = document.model().bounds();
    EXPECT_NEAR(length(box.low), 0, 1e-6);
    EXPECT_NEAR(length(box.high - Vec3{300, 200, 0}), 0, 1e-6);
    EXPECT_TRUE(document.isSelected({Entity::Kind::Instance, id}));

    // It is one thing: it is not opened. Another picture takes its place in the same size.
    document.open(id);
    EXPECT_TRUE(document.path().empty());
    const Id material = commands::pictureIn(document.model(), one.definition);
    ASSERT_NE(material, NONE);
    Material other = document.model().materials[material];
    other.texture = "other.png";
    commands::changeMaterial(document, material, other, encodePng({1, 1, Bytes(4, 200)}));
    EXPECT_EQ(document.model().materials[material].texture, "other.png");
    EXPECT_NEAR(length(document.model().bounds().high - Vec3{300, 200, 0}), 0, 1e-6);
    hand.editor.undo();
    EXPECT_EQ(document.model().materials[material].texture, "small.png");
    document.select({{Entity::Kind::Instance, id}});

    // Kept in a file, and a face like others when it is exploded.
    const file::Contents back = file::read(file::write({document.model(), hand.editor.camera(), {}}));
    EXPECT_TRUE(back.model.definition(back.model.root().instances[*back.model.root().instances.ids().begin()].definition).isPicture);
    EXPECT_EQ(back.model.textures.size(), 1U);
    commands::explode(document);
    ASSERT_EQ(hand.mesh().faces.size(), 1U);
    const Face& face = hand.mesh().faces[*hand.mesh().faces.ids().begin()];
    ASSERT_TRUE(face.look.frontPlacement);
    const TexturePins pins = pinsOf(face.plane, face.look.frontPlacement, false);
    EXPECT_NEAR(length(pins.origin), 0, 1e-6);
    // One tile is as wide as the picture.
    EXPECT_NEAR(length((pins.right - pins.origin) * (document.model().materials[face.look.front].width / 1000) - Vec3{300, 0, 0}), 0, 1e-6);
    for (const Id e : hand.mesh().edges.ids())
        EXPECT_FALSE(hand.mesh().edges[e].hidden);
    EXPECT_TRUE(hand.mesh().problems().empty());
}

TEST(Pictures, ItsSizeIsTyped)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.editor.placePicture("small.png", smallPicture(), false);
    hand.click({100, 0, 0});
    ASSERT_TRUE(hand.type("600"));
    EXPECT_NEAR(length(document.model().bounds().high - Vec3{700, 400, 0}), 0, 1e-6);
    hand.editor.placePicture("small.png", smallPicture(), false);
    hand.press(Key::Escape);
    EXPECT_FALSE(document.isRunning());
    EXPECT_EQ(document.activeContent().instances.size(), 1U);
}

TEST(Pictures, OneBecomesTheTextureOfAFace)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.box(600, 400, 300);
    hand.editor.placePicture("small.png", smallPicture(), true);
    hand.click({0, 0, 300});
    hand.move({150, 100, 300});
    hand.click({150, 100, 300});
    EXPECT_FALSE(document.isRunning());
    EXPECT_TRUE(document.activeContent().instances.empty());
    ASSERT_EQ(document.model().materials.size(), 1U);
    const Material& material = document.model().materials[*document.model().materials.ids().begin()];
    EXPECT_NEAR(material.width, 150, 1e-6);
    EXPECT_NEAR(material.height, 100, 1e-6);
    int painted = 0;
    for (const Id f : hand.mesh().faces.ids())
        if (const Face& face = hand.mesh().faces[f]; face.look.front != NONE || face.look.back != NONE)
        {
            ++painted;
            EXPECT_NEAR(std::abs(face.plane.normal.z), 1, 1e-9);
            const bool back = face.look.back != NONE;
            const TexturePins pins = pinsOf(face.plane, back ? face.look.backPlacement : face.look.frontPlacement, back);
            EXPECT_NEAR(length(pins.origin - Vec3{0, 0, 300}), 0, 1e-6);
            EXPECT_NEAR(length(pins.right - Vec3{1000, 0, 300}), 0, 1e-6);
            EXPECT_NEAR(length(pins.up - Vec3{0, 1000, 300}), 0, 1e-6);
        }
    EXPECT_EQ(painted, 1);
    hand.editor.undo();
    EXPECT_TRUE(document.model().materials.empty());
}

TEST(Sentences, TellWhatAnEntryOfAMenuDoes)
{
    EXPECT_NE(sentenceFor("Unhide", "All"), sentenceFor("Unlock", "All"));
    EXPECT_NE(sentenceFor("View", "Axes"), sentenceFor("Tools", "Axes")) << "shown, or put elsewhere";
    EXPECT_NE(sentenceFor("View", "Shadows"), sentenceFor("Window", "Shadows"));
    EXPECT_EQ(sentenceFor("Draw", "Line"), instructionsFor(ToolKind::Line).what);
    EXPECT_NE(sentenceFor("Context", "Select"), sentenceFor("Tools", "Select"));
    EXPECT_FALSE(sentenceFor("Edit", "Undo Move").empty());
    EXPECT_TRUE(sentenceFor("File", "no such entry").empty());
}
