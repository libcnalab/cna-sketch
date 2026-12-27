// SPDX-License-Identifier: MIT
#include <numbers>

#include "Hand.hpp"
#include "core/Edit.hpp"

using namespace sketch;

namespace
{
    Id faceAt(const Mesh& mesh, Vec3 p)
    {
        for (const Id f : mesh.faces.ids())
            if (mesh.faces[f].plane.contains(p) && mesh.faceContains(f, p))
                return f;
        return NONE;
    }
    void expectSound(const Hand& hand)
    {
        for (const auto& problem : hand.mesh().problems())
            ADD_FAILURE() << problem;
        for (const auto& message : hand.messages)
            ADD_FAILURE() << "said: " << message;
    }
    void selectAll(Hand& hand)
    {
        hand.use(ToolKind::Select);
        hand.editor.selectAll();
    }
}

TEST(MoveTool, MovesTheSelectionByATypedLength)
{
    Hand hand;
    hand.box(200, 100, 80);
    selectAll(hand);
    hand.use(ToolKind::Move);
    hand.click({200, 0, 0});
    hand.move({300, 0, 0});
    EXPECT_EQ(hand.tip(), "On Red Axis");
    EXPECT_NEAR(hand.mesh().bounds().low.x, 100, 3) << "it is shown on the way";
    EXPECT_TRUE(hand.type("150"));
    EXPECT_TRUE(same(hand.mesh().bounds().low, {150, 0, 0}));
    EXPECT_TRUE(hand.type("40")) << "and again";
    EXPECT_TRUE(same(hand.mesh().bounds().low, {40, 0, 0}));
    EXPECT_TRUE(hand.mesh().isSolid());
    expectSound(hand);
    hand.editor.undo();
    EXPECT_TRUE(same(hand.mesh().bounds().low, {0, 0, 0}));
}

TEST(MoveTool, TakesWhatIsClickedAndStretchesTheRest)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Move);
    hand.click({100, 0, 80}); // the middle of the upper edge
    hand.press(Key::Up);
    hand.move({100, 0, 120});
    EXPECT_TRUE(hand.type("40"));
    EXPECT_NEAR(hand.mesh().volume(), 200 * 100 * 80 + 0.5 * 40 * 100 * 200, 1);
    EXPECT_TRUE(hand.editor.document.selection().empty());
    expectSound(hand);
}

TEST(MoveTool, EscapePutsEverythingBack)
{
    Hand hand;
    hand.box(200, 100, 80);
    selectAll(hand);
    hand.use(ToolKind::Move);
    hand.click({200, 0, 0});
    hand.move({300, 0, 0});
    hand.press(Key::Escape);
    EXPECT_TRUE(same(hand.mesh().bounds().low, {0, 0, 0}));
    EXPECT_FALSE(hand.editor.document.isRunning());
    EXPECT_FALSE(hand.editor.document.selection().empty());
}

TEST(MoveTool, CtrlOfAShortcutDoesNotSwitchToCopying)
{
    Hand hand;
    hand.box(50, 50, 40);
    selectAll(hand);
    hand.use(ToolKind::Move);
    hand.editor.key(Key::Ctrl, true, {.ctrl = true});
    hand.editor.shortcut(); // Ctrl+C
    hand.editor.shortcut(); // Ctrl+B, with the Ctrl key still down
    hand.editor.key(Key::Ctrl, false, {});
    hand.click({50, 0, 0});
    hand.move({150, 0, 0});
    EXPECT_TRUE(hand.type("100"));
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
}

TEST(MoveTool, CopiesInRows)
{
    Hand hand;
    hand.box(50, 50, 40);
    selectAll(hand);
    hand.use(ToolKind::Move);
    hand.press(Key::Ctrl, {.ctrl = true});
    hand.click({50, 0, 0});
    hand.move({150, 0, 0});
    EXPECT_TRUE(hand.type("100"));
    EXPECT_EQ(hand.mesh().faces.size(), 12U);
    EXPECT_TRUE(hand.type("4x"));
    EXPECT_EQ(hand.mesh().faces.size(), 30U);
    EXPECT_NEAR(hand.mesh().bounds().high.x, 450, 1e-6);
    EXPECT_TRUE(hand.type("/2"));
    EXPECT_EQ(hand.mesh().faces.size(), 16U) << "three boxes side by side, with one wall between two of them";
    EXPECT_NEAR(hand.mesh().bounds().high.x, 150, 1e-6);
    expectSound(hand);
}

TEST(RotateTool, TurnsByATypedAngle)
{
    Hand hand;
    hand.box(200, 100, 80);
    selectAll(hand);
    hand.use(ToolKind::Rotate);
    hand.press(Key::Up); // about the blue axis
    hand.click({0, 0, 0});
    hand.click({200, 0, 0});
    hand.move({180, 160, 0});
    EXPECT_TRUE(hand.editor.tool().measure().ends_with("°"));
    EXPECT_TRUE(hand.type("90"));
    const Box box = hand.mesh().bounds();
    EXPECT_TRUE(same(box.low, {-100, 0, 0}, 1e-6)) << box.low.x << " " << box.low.y;
    EXPECT_TRUE(same(box.high, {0, 200, 80}, 1e-6));
    EXPECT_TRUE(hand.mesh().isSolid());
    expectSound(hand);
    EXPECT_TRUE(hand.type("180"));
    EXPECT_TRUE(same(hand.mesh().bounds().low, {-200, -100, 0}, 1e-6));
}

TEST(RotateTool, DraggingFromTheCenterGivesTheAxis)
{
    Hand hand;
    hand.box(200, 100, 80);
    selectAll(hand);
    hand.use(ToolKind::Rotate);
    hand.drag({0, 0, 80}, {200, 0, 80}); // about the red axis
    hand.click({0, 0, 0});
    hand.move({0, -80, 60});
    EXPECT_TRUE(hand.type("90"));
    const Box box = hand.mesh().bounds();
    EXPECT_NEAR(box.low.x, 0, 1e-6);
    EXPECT_NEAR(box.high.x, 200, 1e-6);
    EXPECT_NEAR(box.high.y - box.low.y, 80, 1e-6);
    EXPECT_NEAR(box.high.z - box.low.z, 100, 1e-6);
    EXPECT_TRUE(hand.mesh().isSolid());
    expectSound(hand);
}

TEST(RotateTool, AtACornerItTakesTheEdgesThatMeetThere)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Rotate);
    hand.move({200, 0, 80});
    Overlay overlay;
    hand.editor.tool().draw(overlay);
    EXPECT_EQ(overlay.hovered.size(), 3U);
    hand.press(Key::Up);
    hand.click({200, 0, 80});
    hand.click({200, 100, 80});
    hand.move({150, 100, 80});
    EXPECT_TRUE(hand.type("30"));
    EXPECT_NE(hand.mesh().findVertex({150, 100 * std::sqrt(0.75), 80}), NONE);
    EXPECT_NE(hand.mesh().findVertex({200, 0, 80}), NONE);
    expectSound(hand);
}

TEST(RotateTool, CopiesAroundACircle)
{
    Hand hand;
    hand.use(ToolKind::Line);
    hand.click({50, 0, 0});
    hand.move({100, 0, 0});
    hand.type("50");
    hand.press(Key::Escape);
    selectAll(hand);
    hand.use(ToolKind::Rotate);
    hand.press(Key::Ctrl, {.ctrl = true});
    hand.press(Key::Up);
    hand.click({0, 0, 0});
    hand.click({50, 0, 0});
    hand.move({150, 150, 0});
    EXPECT_TRUE(hand.type("30"));
    EXPECT_TRUE(hand.type("11x"));
    EXPECT_EQ(hand.mesh().edges.size(), 12U);
    expectSound(hand);
}

TEST(ScaleTool, StretchesByTheGripOfASide)
{
    Hand hand;
    hand.box(200, 100, 80);
    selectAll(hand);
    hand.use(ToolKind::Scale);
    hand.move({100, 50, 80});
    EXPECT_EQ(hand.tip(), "Blue Scale from the Opposite Side");
    EXPECT_EQ(hand.editor.tool().measureLabel(), "Blue Scale");
    hand.click({100, 50, 80}); // the middle of the top
    ASSERT_TRUE(hand.editor.document.isRunning());
    hand.move({100, 50, 130});
    EXPECT_TRUE(hand.type("2"));
    EXPECT_TRUE(same(hand.mesh().bounds().high, {200, 100, 160}, 1e-6));
    EXPECT_TRUE(hand.type("40mm")) << "a size instead of a factor";
    EXPECT_TRUE(same(hand.mesh().bounds().high, {200, 100, 40}, 1e-6));
    expectSound(hand);
}

TEST(ScaleTool, TheGripsFollowWhatIsTyped)
{
    Hand hand;
    hand.box(200, 100, 80);
    selectAll(hand);
    hand.use(ToolKind::Scale);
    const auto highest = [&] {
        double z = -INFINITY;
        for (const auto& cube : hand.editor.overlay().cubes)
            z = std::max(z, cube.at.z);
        return z;
    };
    hand.click({100, 50, 80});
    hand.move({100, 50, 130});
    ASSERT_TRUE(hand.type("2"));
    EXPECT_NEAR(highest(), 160, 1e-6) << "before the mouse moves";
    // Wherever the mouse goes then, another factor is still meant for the box as it was.
    hand.move({600, -200, 0});
    ASSERT_TRUE(hand.type("40mm"));
    EXPECT_NEAR(hand.mesh().bounds().high.z, 40, 1e-6);
    EXPECT_NEAR(highest(), 40, 1e-6);
    expectSound(hand);
}

TEST(ScaleTool, ShowsTheFactorsThatWereTyped)
{
    Hand hand;
    hand.use(ToolKind::Rectangle);
    hand.click({0, 0, 0});
    hand.move({200, 100, 0});
    ASSERT_TRUE(hand.type("200, 100"));
    selectAll(hand);
    hand.use(ToolKind::Scale);
    hand.click({200, 0, 0});
    hand.move({260, -30, 0});
    ASSERT_TRUE(hand.type("2, 1.5"));
    EXPECT_TRUE(same(hand.mesh().bounds().size(), {400, 150, 0}, 1e-6));
    EXPECT_EQ(hand.editor.tool().measure(), "2, 1.5");
}

TEST(ScaleTool, KeepsProportionsAtTheCorners)
{
    Hand hand;
    hand.box(200, 100, 80);
    selectAll(hand);
    hand.use(ToolKind::Scale);
    hand.move({200, 0, 80});
    EXPECT_EQ(hand.tip(), "Uniform Scale from the Opposite Side");
    hand.click({200, 0, 80});
    hand.move({260, -30, 110});
    EXPECT_TRUE(hand.type("1.5"));
    const Vec3 size = hand.mesh().bounds().size();
    EXPECT_TRUE(same(size, {300, 150, 120}, 1e-6));
    EXPECT_NEAR(hand.mesh().bounds().high.y, 100, 1e-6) << "the corner across stays";
    expectSound(hand);
}

TEST(OffsetTool, MakesABorderInsideAFace)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Offset);
    hand.move({100, 8, 80});
    ASSERT_EQ(hand.editor.overlay().dots.size(), 1U);
    EXPECT_TRUE(same(hand.editor.overlay().dots[0].at, {100, 0, 80}, 0.5)) << "from there the distance counts";
    EXPECT_EQ(hand.tip(), "On Edge");
    hand.click({100, 8, 80});
    hand.move({100, 25, 80});
    EXPECT_EQ(hand.editor.overlay().hovered.size(), 1U) << "the face stays marked";
    EXPECT_TRUE(hand.type("20"));
    EXPECT_EQ(hand.mesh().faces.size(), 7U);
    const Id inner = faceAt(hand.mesh(), {100, 50, 80});
    ASSERT_NE(inner, NONE);
    EXPECT_NEAR(hand.mesh().area(inner), 160 * 60, 1e-6);
    EXPECT_TRUE(hand.type("10"));
    EXPECT_NEAR(hand.mesh().area(faceAt(hand.mesh(), {100, 50, 80})), 180 * 80, 1e-6);
    EXPECT_EQ(hand.mesh().faces.size(), 7U);
    expectSound(hand);
}

TEST(OffsetTool, ADoubleClickRepeatsTheDistance)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Offset);
    hand.doubleClick({200, 45, 45});
    EXPECT_EQ(hand.mesh().faces.size(), 7U) << "there is nothing to repeat yet, so it goes to the mouse";
    hand.editor.undo();
    hand.use(ToolKind::Offset);
    hand.click({100, 8, 80});
    hand.move({100, 25, 80});
    EXPECT_TRUE(hand.type("20"));
    for (int i = 0; i < 2; ++i)
    {
        hand.doubleClick({200, 45, 45});
        EXPECT_EQ(hand.mesh().faces.size(), 8U);
        EXPECT_NEAR(hand.mesh().area(faceAt(hand.mesh(), {200, 45, 45})), 60 * 40, 1e-6) << "wherever on the face it was";
        hand.editor.undo();
        EXPECT_EQ(hand.mesh().faces.size(), 7U) << "one step";
    }
    hand.click({200, 45, 45});
    hand.click({200, 30, 45});
    EXPECT_NEAR(hand.mesh().area(faceAt(hand.mesh(), {200, 50, 45})), 40 * 20, 1) << "two clicks elsewhere go to the mouse";
    expectSound(hand);
}

TEST(OffsetTool, OfACircleIsACircle)
{
    Hand hand;
    hand.use(ToolKind::Circle);
    hand.click({0, 0, 0});
    hand.move({80, 0, 0});
    EXPECT_TRUE(hand.type("100"));
    ASSERT_EQ(hand.mesh().faces.size(), 1U);
    hand.use(ToolKind::Offset);
    hand.click({60, -60, 0});
    hand.move({30, -30, 0});
    EXPECT_TRUE(hand.type("20"));
    EXPECT_EQ(hand.mesh().faces.size(), 2U);
    int circles = 0;
    std::set<Id> used;
    for (const Id e : hand.mesh().edges.ids())
        used.insert(hand.mesh().edges[e].curve);
    for (const Id c : used)
        circles += c != NONE && hand.mesh().curves[c].kind == Curve::Kind::Circle ? 1 : 0;
    EXPECT_EQ(circles, 2);
    expectSound(hand);
}

TEST(FollowMeTool, FollowsSelectedEdges)
{
    Hand hand;
    hand.box(200, 100, 80);
    // A groove at the upper corner of the front, cut around the top.
    hand.use(ToolKind::Line);
    hand.click({0, 0, 60});
    hand.click({20, 0, 80});
    ASSERT_EQ(hand.mesh().faces.size(), 7U);
    hand.use(ToolKind::Select);
    hand.click({100, 50, 80});
    ASSERT_EQ(hand.editor.document.selection().size(), 1U);
    hand.use(ToolKind::FollowMe);
    hand.move({6, 0, 74});
    hand.click({6, 0, 74});
    EXPECT_TRUE(hand.mesh().isSolid());
    const double low = 200 * 100, high = 160 * 60, middle = 180 * 80;
    EXPECT_NEAR(hand.mesh().volume(), low * 60 + 20.0 / 6 * (low + 4 * middle + high), 1);
    expectSound(hand);
}

TEST(FollowMeTool, FollowsTheMouseAlongEdges)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Line);
    hand.click({0, 0, 60});
    hand.click({20, 0, 80});
    hand.use(ToolKind::FollowMe);
    hand.click({6, 0, 74});
    hand.move({0, 100, 80});
    hand.click({0, 100, 80});
    EXPECT_TRUE(hand.mesh().isSolid());
    EXPECT_NEAR(hand.mesh().volume(), 200 * 100 * 80 - 0.5 * 20 * 20 * 100, 1);
    expectSound(hand);
}

TEST(FollowMeTool, EndsWhereTheMouseIs)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Line);
    hand.click({0, 0, 60});
    hand.click({20, 0, 80});
    hand.use(ToolKind::FollowMe);
    hand.click({6, 0, 74});
    hand.move({0, 30, 80});
    EXPECT_EQ(hand.editor.tool().measure().substr(0, 2), "30");
    const Overlay seen = hand.editor.overlay();
    ASSERT_EQ(seen.dots.size(), 1U);
    EXPECT_NEAR(distance(seen.dots[0].at, {0, 30, 80}), 0, 0.5);
    EXPECT_EQ(seen.lines.size(), 7U) << "three corners along the way, the profile at its end, and the way";
    // The middle of the edge draws the mouse to it.
    hand.move({0, 50, 80});
    EXPECT_EQ(hand.editor.tool().measure(), "50 mm");
    hand.click({0, 50, 80});
    EXPECT_TRUE(hand.mesh().isSolid());
    EXPECT_NEAR(hand.mesh().volume(), 200 * 100 * 80 - 0.5 * 20 * 20 * 50, 1);
    expectSound(hand);
}

TEST(FollowMeTool, GoesTheWayTheMouseWent)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Line);
    hand.click({0, 0, 60});
    hand.click({20, 0, 80});
    hand.use(ToolKind::FollowMe);
    hand.click({6, 0, 74});
    // Around three sides, though the shortest way to the last one begins at the other end of the front.
    hand.move({0, 40, 80});
    hand.move({60, 100, 80});
    EXPECT_NEAR(std::stod(hand.editor.tool().measure()), 160, 1);
    hand.move({200, 50, 80});
    EXPECT_EQ(hand.editor.tool().measure(), "350 mm");
    // And back again.
    hand.move({100, 100, 80});
    EXPECT_EQ(hand.editor.tool().measure(), "200 mm");
    hand.move({200, 50, 80});
    hand.click({200, 50, 80});
    EXPECT_TRUE(hand.mesh().isSolid());
    expectSound(hand);
}

TEST(FollowMeTool, AltGoesAllAroundAFace)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Line);
    hand.click({0, 0, 60});
    hand.click({20, 0, 80});
    hand.use(ToolKind::FollowMe);
    hand.click({6, 0, 74});
    hand.move({100, 50, 80}, {.alt = true});
    EXPECT_EQ(hand.editor.tool().measure(), "600 mm");
    hand.click({100, 50, 80}, {.alt = true});
    EXPECT_TRUE(hand.mesh().isSolid());
    const double low = 200 * 100, high = 160 * 60, middle = 180 * 80;
    EXPECT_NEAR(hand.mesh().volume(), low * 60 + 20.0 / 6 * (low + 4 * middle + high), 1);
    expectSound(hand);
}

TEST(TapeMeasureTool, MeasuresAndLeavesGuides)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::TapeMeasure);
    hand.click({60, 0, 0}); // on an edge: a guide beside it
    hand.move({60, -50, 0});
    const auto lines = hand.editor.overlay().lines;
    EXPECT_EQ(lines.front().color, colors::GREEN) << "it is measured along the green axis";
    EXPECT_TRUE(lines.back().endless && lines.back().dashed) << "the guide that comes";
    EXPECT_TRUE(hand.type("70"));
    const auto& guides = hand.editor.document.activeContent().guides;
    ASSERT_EQ(guides.size(), 1U);
    EXPECT_TRUE(guides[0].isLine());
    EXPECT_NEAR(guides[0].point.y, -70, 1e-6);
    hand.click({0, 0, 80});
    hand.click({200, 0, 80});
    EXPECT_EQ(hand.editor.document.activeContent().guides.size(), 1U) << "from corner to corner it only measures";
    EXPECT_EQ(hand.editor.tool().measure(), "200 mm");
    std::string question;
    hand.editor.confirm = [&](const std::string& text, std::function<void()> yes) {
        question = text;
        yes();
    };
    EXPECT_TRUE(hand.type("400"));
    EXPECT_FALSE(question.empty());
    EXPECT_TRUE(same(hand.mesh().bounds().high, {400, 200, 160}, 1e-6));
    expectSound(hand);
}

TEST(TapeMeasureTool, APointIsLinkedToWhereItWasMeasuredFrom)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::TapeMeasure);
    hand.click({200, 0, 80});
    hand.move({300, -100, 0});
    hand.click({300, -100, 0});
    Document& document = hand.editor.document;
    const auto& guides = document.activeContent().guides;
    ASSERT_EQ(guides.size(), 1U);
    EXPECT_FALSE(guides[0].isLine());
    ASSERT_TRUE(guides[0].from);
    EXPECT_TRUE(same(*guides[0].from, {200, 0, 80}, 1e-6));
    // The line is a thing to click, and goes along when it is moved.
    hand.use(ToolKind::Select);
    hand.click({250, -50, 40});
    EXPECT_TRUE(document.selection().contains({Entity::Kind::Guide, 0}));
    const Vec3 before = guides[0].point;
    document.begin("Move");
    transformEntities(document, document.selection(), Transform::translation({0, 0, 50}));
    document.commit();
    EXPECT_TRUE(same(*document.activeContent().guides[0].from, {200, 0, 130}, 1e-6));
    EXPECT_TRUE(same(document.activeContent().guides[0].point, before + Vec3{0, 0, 50}, 1e-6));
}

TEST(ProtractorTool, MakesAGuideAtAnAngle)
{
    Hand hand;
    hand.use(ToolKind::Protractor);
    hand.press(Key::Up);
    hand.click({0, 0, 0});
    hand.click({100, 0, 0});
    hand.move({150, 90, 0});
    EXPECT_TRUE(hand.type("30"));
    const auto& guides = hand.editor.document.activeContent().guides;
    ASSERT_EQ(guides.size(), 1U);
    EXPECT_NEAR(std::abs(guides[0].direction.y), 0.5, 1e-9);
    EXPECT_TRUE(hand.type("1:1"));
    EXPECT_NEAR(std::abs(hand.editor.document.activeContent().guides[0].direction.y), std::sqrt(0.5), 1e-9);
    expectSound(hand);
}

TEST(Editor, FliesToStandardViews)
{
    Hand hand;
    hand.box(200, 100, 80);
    bool moving = false;
    hand.editor.onMotion = [&] { moving = true; };
    const Camera before = hand.editor.camera();
    hand.editor.look(StandardView::Top);
    EXPECT_TRUE(moving);
    EXPECT_EQ(hand.editor.camera(), before);
    int steps = 0;
    while (hand.editor.advance(0.05) && steps < 100)
    {
        ++steps;
        EXPECT_NEAR(length(hand.editor.camera().up), 1, 1e-6);
    }
    EXPECT_GT(steps, 3);
    EXPECT_LT(steps, 20);
    EXPECT_NEAR(dot(hand.editor.camera().forward(), {0, 0, -1}), 1, 1e-9);
    hand.editor.previousView();
    while (hand.editor.advance(0.05))
        ;
    EXPECT_EQ(hand.editor.camera(), before);
}

// ---- a vertex by itself -----------------------------------------------------------------------------

TEST(Move, ACornerByItself)
{
    Hand hand;
    hand.box(100, 80, 60);
    hand.use(ToolKind::Move);
    hand.move({100, 0, 60});
    EXPECT_TRUE(hand.editor.overlay().hovered.empty());
    hand.click({100, 0, 60});
    hand.move({100, 0, 90});
    hand.click({100, 0, 90});
    EXPECT_NE(hand.mesh().findVertex({100, 0, 90}), NONE);
    EXPECT_NE(hand.mesh().findVertex({0, 0, 60}), NONE);
    EXPECT_NE(hand.mesh().findVertex({100, 80, 60}), NONE);
    EXPECT_EQ(hand.mesh().vertices.size(), 8U);
    EXPECT_EQ(hand.mesh().faces.size(), 7U) << "the top is folded";
    EXPECT_TRUE(hand.mesh().problems().empty());
    ASSERT_TRUE(hand.type("50"));
    EXPECT_NE(hand.mesh().findVertex({100, 0, 110}), NONE);
    EXPECT_EQ(hand.mesh().vertices.size(), 8U);
    hand.editor.undo();
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
}

TEST(Move, ACircleGetsAnotherRadiusAtItsQuarters)
{
    Hand hand;
    hand.use(ToolKind::Circle);
    hand.click({0, 0, 0});
    hand.move({100, 0, 0});
    hand.click({100, 0, 0});
    hand.use(ToolKind::Move);
    hand.click({100, 0, 0});
    hand.move({150, 0, 0});
    hand.click({150, 0, 0});
    ASSERT_EQ(hand.mesh().curves.size(), 1U);
    for (const Id c : hand.mesh().curves.ids())
    {
        EXPECT_EQ(hand.mesh().curves[c].kind, Curve::Kind::Circle);
        EXPECT_NEAR(hand.mesh().curves[c].radius, 150, 1e-6);
    }
    for (const Id v : hand.mesh().vertices.ids())
        EXPECT_NEAR(length(hand.mesh().position(v)), 150, 1e-6);
    EXPECT_EQ(hand.mesh().faces.size(), 1U);
    EXPECT_TRUE(hand.mesh().problems().empty());
    // Elsewhere the circle goes as a whole.
    const double a = std::numbers::pi / 12;
    const Vec3 between = Vec3{std::cos(a), std::sin(a), 0} * 150;
    ASSERT_NE(hand.mesh().findVertex(between), NONE);
    EXPECT_FALSE(canPull(hand.mesh(), hand.mesh().findVertex(between)));
    hand.move(between);
    EXPECT_FALSE(hand.editor.overlay().hovered.empty());
}

TEST(Move, DimensionsOfACurveGoWithItsShape)
{
    Hand hand;
    Document& document = hand.editor.document;
    const auto draw = [&](Curve::Kind kind, Vec3 center, int count, bool closed) {
        document.begin("Curve");
        Curve curve;
        curve.kind = kind;
        curve.center = center;
        curve.radius = 100;
        curve.segments = 12;
        Mesh::Drawing drawing;
        drawing.curve = document.mesh().curves.add(curve);
        std::vector<Vec3> points;
        for (int i = 0; i < count; ++i)
        {
            const double angle = (closed ? 2 : 1) * std::numbers::pi * i / 12;
            points.push_back(center + Vec3{std::cos(angle), std::sin(angle), 0} * 100);
        }
        (void)document.mesh().addPath(points, closed, drawing);
        document.commit();
        return drawing.curve;
    };
    draw(Curve::Kind::Arc, {}, 13, false);
    const Id circle = draw(Curve::Kind::Circle, {1000, 0, 0}, 12, true);
    document.begin("Dimensions");
    Dimension one{{}, Vec3{0, 100, 0}, {0, 50, 0}, "", 0};
    one.kind = Dimension::Kind::Radius;
    const Id ofArc = document.active().dimensions.add(one);
    one = {{900, 0, 0}, {1100, 0, 0}, {50, 0, 0}, "", 0};
    one.kind = Dimension::Kind::Diameter;
    const Id ofCircle = document.active().dimensions.add(one);
    const Id chord = document.active().dimensions.add({{-100, 0, 0}, {100, 0, 0}, {0, -50, 0}, "", 0});
    document.commit();

    // The end of the arc comes nearer: the whole arc is half as large then.
    document.begin("End");
    (void)pull(document, document.mesh().findVertex({100, 0, 0}), {0, 0, 0});
    document.commit();
    const auto at = [&](Id n) { return document.activeContent().dimensions[n]; };
    EXPECT_NEAR(length(at(chord).b - Vec3{0, 0, 0}), 0, 1e-6);
    EXPECT_NEAR(length(at(chord).a - Vec3{-100, 0, 0}), 0, 1e-6);
    EXPECT_NEAR(length(at(ofArc).a - Vec3{-50, 0, 0}), 0, 1e-6);
    EXPECT_NEAR(length(at(ofArc).b - Vec3{-50, 50, 0}), 0, 1e-6);
    EXPECT_NEAR(length(at(ofArc).offset - Vec3{0, 50, 0}), 0, 1e-6);
    EXPECT_NEAR(length(at(ofCircle).b - Vec3{1100, 0, 0}), 0, 1e-6);

    // Pulled at a quarter, and with a radius that is written.
    document.begin("Quarter");
    (void)pull(document, document.mesh().findVertex({1000, 100, 0}), {1000, 200, 0});
    document.commit();
    EXPECT_NEAR(length(at(ofCircle).b - Vec3{1200, 0, 0}), 0, 1e-6);
    EXPECT_NEAR(length(at(ofCircle).a - Vec3{800, 0, 0}), 0, 1e-6);
    ASSERT_TRUE(commands::reshape(document, circle, 300, 24));
    EXPECT_NEAR(length(at(ofCircle).b - Vec3{1300, 0, 0}), 0, 1e-6);
    EXPECT_NEAR(length(at(ofCircle).a - Vec3{700, 0, 0}), 0, 1e-6);
    EXPECT_NEAR(length(at(ofArc).b - Vec3{-50, 50, 0}), 0, 1e-6);
    hand.editor.undo();
    hand.editor.undo();
    hand.editor.undo();
    EXPECT_NEAR(length(document.activeContent().dimensions[ofArc].b - Vec3{0, 100, 0}), 0, 1e-6);
}

TEST(Move, TheEndAndTheMiddleOfAnArc)
{
    Hand hand;
    Document& document = hand.editor.document;
    document.begin("Arc");
    Curve arc;
    arc.kind = Curve::Kind::Arc;
    arc.radius = 100;
    arc.segments = 12;
    Mesh::Drawing drawing;
    drawing.curve = document.mesh().curves.add(arc);
    std::vector<Vec3> points;
    for (int i = 0; i <= 12; ++i)
        points.push_back(Vec3{-std::cos(std::numbers::pi * i / 12), std::sin(std::numbers::pi * i / 12), 0} * 100);
    (void)document.mesh().addPath(points, false, drawing);
    document.commit();
    const auto isRound = [&] {
        const auto& mesh = hand.mesh();
        const Curve& curve = mesh.curves[*mesh.curves.ids().begin()];
        EXPECT_EQ(curve.kind, Curve::Kind::Arc);
        for (const Id v : mesh.vertices.ids())
            EXPECT_NEAR(distance(mesh.position(v), curve.center), curve.radius, 1e-6);
        EXPECT_EQ(mesh.edges.size(), 12U);
        EXPECT_TRUE(mesh.problems().empty());
        return curve.radius;
    };
    document.begin("Middle");
    pull(document, hand.mesh().findVertex({0, 100, 0}), {0, 40, 0});
    document.commit();
    EXPECT_NEAR(isRound(), (100.0 * 100 + 40 * 40) / 80, 1e-6);
    EXPECT_NE(hand.mesh().findVertex({-100, 0, 0}), NONE);
    EXPECT_NE(hand.mesh().findVertex({0, 40, 0}), NONE);
    document.begin("To the other side");
    pull(document, hand.mesh().findVertex({0, 40, 0}), {0, -50, 0});
    document.commit();
    EXPECT_NEAR(isRound(), (100.0 * 100 + 50 * 50) / 100, 1e-6);
    EXPECT_NE(hand.mesh().findVertex({0, -50, 0}), NONE);
    document.begin("End");
    pull(document, hand.mesh().findVertex({100, 0, 0}), {-100, 400, 0});
    document.commit();
    EXPECT_NEAR(isRound(), 2 * (100.0 * 100 + 50 * 50) / 100, 1e-6);
    EXPECT_NE(hand.mesh().findVertex({-100, 0, 0}), NONE);
    EXPECT_NE(hand.mesh().findVertex({-100, 400, 0}), NONE);
}

TEST(Move, ADimensionGoesWithACorner)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    document.begin("Dimension");
    Dimension one;
    one.a = {0, 0, 60};
    one.b = {100, 0, 60};
    one.offset = {0, -20, 0};
    const Id d = document.active().dimensions.add(one);
    document.commit();
    document.begin("Move");
    pull(document, hand.mesh().findVertex({100, 0, 60}), {140, 0, 60});
    document.commit();
    EXPECT_NEAR(length(document.activeContent().dimensions[d].b - Vec3{140, 0, 60}), 0, 1e-9);
    EXPECT_NEAR(length(document.activeContent().dimensions[d].a - Vec3{0, 0, 60}), 0, 1e-9);
}

TEST(ScaleTool, GripsBehindTheModelAreNotThere)
{
    Hand hand;
    hand.box(100, 80, 60);
    hand.editor.selectAll();
    hand.use(ToolKind::Scale);
    EXPECT_EQ(hand.editor.overlay().cubes.size(), 19U) << "seven of the 26 are behind the box";
    hand.move({0, 80, 0});
    for (const auto& cube : hand.editor.overlay().cubes)
        EXPECT_FALSE(same(cube.at, {0, 80, 0})) << "the hidden corner cannot be taken";
    hand.move({100, 0, 60});
    EXPECT_TRUE(hand.editor.overlay().tip);
    hand.editor.document.begin("Look through");
    hand.editor.document.change().style.xray = true;
    hand.editor.document.commit();
    EXPECT_EQ(hand.editor.overlay().cubes.size(), 26U);
}
