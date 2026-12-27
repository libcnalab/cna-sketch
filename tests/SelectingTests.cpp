// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <set>

#include "Hand.hpp"
#include "core/Edit.hpp"
#include "core/File.hpp"
#include "core/Openings.hpp"

using namespace sketch;

namespace
{
    Id faceTo(const Mesh& mesh, Vec3 normal)
    {
        for (const Id f : mesh.faces.ids())
            if (dot(mesh.faces[f].plane.normal, normal) > 0.99)
                return f;
        return NONE;
    }
}

TEST(Selecting, WhatBelongsToAFace)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    const Id top = faceTo(hand.mesh(), Z_AXIS);
    document.select({{Entity::Kind::Face, top}});
    const auto count = [&](commands::Reach how, Entity::Kind kind) { return std::ranges::count(commands::extended(document, how), kind, &Entity::kind); };
    EXPECT_EQ(count(commands::Reach::BoundingEdges, Entity::Kind::Edge), 4);
    EXPECT_EQ(count(commands::Reach::BoundingEdges, Entity::Kind::Face), 1);
    EXPECT_EQ(count(commands::Reach::ConnectedFaces, Entity::Kind::Face), 5);
    EXPECT_EQ(count(commands::Reach::AllConnected, Entity::Kind::Edge), 12);
    EXPECT_EQ(count(commands::Reach::SameMaterial, Entity::Kind::Face), 6);

    const Id layer = commands::addLayer(document);
    commands::moveToLayer(document, layer);
    EXPECT_EQ(count(commands::Reach::SameLayer, Entity::Kind::Face), 1);
    EXPECT_NEAR(commands::areaOfSelection(document), 8000, 1e-6);
    EXPECT_NEAR(commands::areaOnLayer(document, layer), 8000, 1e-6);
    EXPECT_NEAR(commands::areaOnLayer(document, 0), 8000 + 2 * 60 * 180, 1e-6);
}

TEST(Selecting, AreasInAScaledGroup)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    const Id group = commands::makeInstance(document, Definition::Kind::Group);
    document.begin("Scale");
    document.active().instances[group].at = document.active().instances[group].at * Transform::scaling({}, {2, 3, 5});
    document.commit();
    document.open(group);
    document.select({{Entity::Kind::Face, faceTo(hand.mesh(), Z_AXIS)}});
    EXPECT_NEAR(commands::areaOfSelection(document), 48000, 1e-6);
}

TEST(Selecting, EdgesAreDivided)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    const Id edge = hand.mesh().findEdge(hand.mesh().findVertex({0, 0, 60}), hand.mesh().findVertex({100, 0, 60}));
    ASSERT_NE(edge, NONE);
    document.select({{Entity::Kind::Edge, edge}});
    commands::divide(document, 5);
    EXPECT_TRUE(hand.mesh().problems().empty());
    EXPECT_EQ(hand.mesh().edges.size(), 16U);
    EXPECT_EQ(document.selection().size(), 5U);
    for (int i = 1; i < 5; ++i)
        EXPECT_NE(hand.mesh().findVertex({i * 20.0, 0, 60}), NONE);
    EXPECT_NEAR(hand.mesh().volume(), 480000, 1e-3);
    hand.editor.undo();
    EXPECT_EQ(hand.mesh().edges.size(), 12U);
}

TEST(Selecting, CurvesGetACenterAndComeApart)
{
    Hand hand;
    hand.use(ToolKind::Circle);
    hand.click({100, 100, 0});
    hand.move({150, 100, 0});
    ASSERT_TRUE(hand.type("40"));
    Document& document = hand.editor.document;
    const Id any = *hand.mesh().edges.ids().begin();
    document.select({{Entity::Kind::Edge, any}});
    EXPECT_EQ(commands::markCenters(document), 1U);
    const auto& guides = document.activeContent().guides;
    ASSERT_EQ(guides.size(), 1U);
    EXPECT_LT(distance(guides[*guides.ids().begin()].point, {100, 100, 0}), 1e-6);
    commands::explodeCurves(document);
    EXPECT_TRUE(hand.mesh().problems().empty());
    EXPECT_EQ(hand.mesh().edges[any].curve, NONE);
    EXPECT_TRUE(hand.mesh().curves.empty());
    EXPECT_EQ(commands::markCenters(document), 0U);
}

TEST(TwoPoint, UprightLinesStayUpright)
{
    Hand hand;
    Editor& editor = hand.editor;
    const auto lean = [&] {
        const auto a = editor.projection().toPixel({0, 0, 0}), b = editor.projection().toPixel({0, 0, 300});
        return std::abs(a->x - b->x);
    };
    const Camera before = editor.camera();
    EXPECT_GT(lean(), 1);
    const auto middle = editor.projection().ray({500, 400});
    editor.setTwoPoint();
    EXPECT_TRUE(editor.camera().twoPoint);
    EXPECT_LT(lean(), 1e-9);
    const auto now = editor.projection().ray({500, 400});
    EXPECT_LT(length(now.direction - middle.direction), 1e-9) << "what is in the middle stays there";
    // There and back between pixels and the model, and by the matrices that the graphics device gets.
    const Vec3 p{120, 40, 75};
    const Vec2 pixel = *editor.projection().toPixel(p);
    const Ray ray = editor.projection().ray(pixel);
    EXPECT_LT(length(cross(ray.direction, normalized(p - ray.origin))), 1e-9);
    const auto view = editor.projection().viewMatrix(), lens = editor.projection().projectionMatrix(1, 10000);
    std::array<double, 4> at{p.x, p.y, p.z, 1};
    for (const auto& m : {view, lens})
    {
        std::array<double, 4> next{};
        for (std::size_t c = 0; c < 4; ++c)
            for (std::size_t r = 0; r < 4; ++r)
                next[c] += at[r] * m[r * 4 + c];
        at = next;
    }
    EXPECT_NEAR((at[0] / at[3] + 1) / 2 * 1000, pixel.x, 1e-6);
    EXPECT_NEAR((1 - at[1] / at[3]) / 2 * 800, pixel.y, 1e-6);

    // It is saved, and turning the view ends it without a jump.
    const Camera kept = file::read(file::write(file::Contents{editor.document.model(), editor.camera(), {}})).camera;
    EXPECT_NEAR(kept.shift, editor.camera().shift, 1e-9);
    EXPECT_TRUE(kept.twoPoint);
    editor.orbit({500, 400}, {500, 400});
    EXPECT_FALSE(editor.camera().twoPoint);
    EXPECT_LT(length(editor.camera().forward() - before.forward()), 1e-9);
    editor.setTwoPoint();
    editor.setPerspective(true);
    EXPECT_FALSE(editor.camera().twoPoint);
    editor.look(StandardView::Top);
    while (editor.advance(0.1))
        ;
    editor.setTwoPoint();
    EXPECT_FALSE(editor.camera().twoPoint);
    EXPECT_FALSE(hand.messages.empty());
}

TEST(AlignView, LooksStraightAtAFace)
{
    Hand hand;
    hand.box(100, 80, 60);
    const Camera start = hand.editor.camera();
    for (const Vec3 normal : {-Y_AXIS, X_AXIS, Z_AXIS})
    {
        hand.editor.setCamera(start); // from where all three are seen
        const Id face = faceTo(hand.mesh(), normal);
        hand.editor.lookAt(hand.mesh().faces[face].plane);
        while (hand.editor.advance(0.1))
            ;
        EXPECT_NEAR(dot(hand.editor.camera().forward(), normal), -1, 1e-6);
        const auto corner = hand.editor.projection().toPixel({100, 80, 60});
        ASSERT_TRUE(corner);
        EXPECT_GT(corner->x, 0);
        EXPECT_LT(corner->x, 1000);
    }
}

TEST(Selecting, SoftEdgesAndPolygons)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    const Id edge = hand.mesh().findEdge(hand.mesh().findVertex({0, 0, 60}), hand.mesh().findVertex({100, 0, 60}));
    document.select({{Entity::Kind::Edge, edge}});
    commands::setSoft(document, true);
    EXPECT_TRUE(hand.mesh().edges[edge].soft && hand.mesh().edges[edge].smooth);
    EXPECT_TRUE(document.selection().empty());
    document.select({{Entity::Kind::Edge, edge}});
    commands::setSoft(document, false);
    EXPECT_FALSE(hand.mesh().edges[edge].soft || hand.mesh().edges[edge].smooth);
}

TEST(Selecting, ACircleThatBecameAPolygonHasHardSides)
{
    for (const bool convert : {false, true})
    {
        Hand hand;
        hand.use(ToolKind::Circle);
        hand.click({100, 100, 0});
        hand.move({150, 100, 0});
        ASSERT_TRUE(hand.type("40"));
        Document& document = hand.editor.document;
        document.select({{Entity::Kind::Edge, *hand.mesh().edges.ids().begin()}});
        if (convert)
            commands::convertToPolygons(document);
        document.begin("Pull");
        (void)document.mesh().pushPull(*hand.mesh().faces.ids().begin(), 50);
        document.commit();
        int soft = 0;
        for (const Id e : hand.mesh().edges.ids())
            soft += hand.mesh().edges[e].soft ? 1 : 0;
        EXPECT_EQ(soft, convert ? 0 : 24);
    }
}

TEST(Slice, BecomesAGroup)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    const Id box = commands::makeInstance(document, Definition::Kind::Group);
    document.begin("Turn and cut");
    document.active().instances[box].at = Transform::rotation({}, Z_AXIS, 0.3) * document.active().instances[box].at;
    Section section;
    section.plane = Plane::through({0, 0, 25}, Z_AXIS);
    const Id cut = document.active().sections.add(section);
    section.plane = Plane::through({0, 0, 500}, Z_AXIS);
    const Id beside = document.active().sections.add(section);
    document.commit();
    const Id made = commands::groupFromSlice(document, cut);
    ASSERT_NE(made, NONE);
    const Instance& slice = document.activeContent().instances[made];
    const Mesh& mesh = document.model().definition(slice.definition).mesh;
    EXPECT_TRUE(mesh.problems().empty());
    EXPECT_EQ(mesh.edges.size(), 4U);
    EXPECT_TRUE(mesh.faces.empty());
    double length = 0;
    for (const Id e : mesh.edges.ids())
    {
        const auto [a, b] = mesh.ends(e);
        length += distance(slice.at.point(a), slice.at.point(b));
        EXPECT_NEAR(slice.at.point(a).z, 25, 1e-6);
    }
    EXPECT_NEAR(length, 360, 1e-6);
    EXPECT_EQ(commands::groupFromSlice(document, beside), NONE);
}

TEST(Reset, ScaleAndSkew)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    const Id box = commands::makeInstance(document, Definition::Kind::Group);
    const auto at = [&] { return document.activeContent().instances[box].at; };
    EXPECT_FALSE(commands::canResetScale(document));
    EXPECT_FALSE(commands::canResetSkew(document));
    document.begin("Bend");
    document.active().instances[box].at = Transform::translation({10, 20, 30}) * Transform::scaling({}, {2, 1, 1}) * Transform::rotation({}, Z_AXIS, 0.5) * Transform::scaling({}, {1, 1, -1});
    document.commit();
    ASSERT_TRUE(commands::canResetSkew(document));
    commands::resetSkew(document);
    EXPECT_FALSE(commands::canResetSkew(document));
    ASSERT_TRUE(commands::canResetScale(document));
    commands::resetScale(document);
    EXPECT_FALSE(commands::canResetScale(document));
    EXPECT_NEAR(at().determinant(), -1, 1e-9) << "what is mirrored stays so";
    EXPECT_LT(distance(at().t, {10, 20, 30}), 1e-9);
}

TEST(Undo, WhatIsStillThereStaysSelected)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    const Selection all = document.selection();
    commands::soften(document, 2, true, false);
    hand.editor.undo();
    EXPECT_EQ(document.selection(), all);
    hand.editor.redo();
    EXPECT_EQ(document.selection(), all);
    hand.editor.undo();
    // What was selected once does not come back.
    hand.editor.deleteSelection();
    hand.editor.undo();
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    EXPECT_TRUE(document.selection().empty());
    // Nor does something else get selected that has the number of what has gone.
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Group);
    hand.editor.undo();
    EXPECT_TRUE(document.selection().empty());
}

TEST(ResetScale, TheDefinitionTakesTheScaleOver)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    const Id first = commands::makeInstance(document, Definition::Kind::Component);
    document.begin("Another");
    Instance other = document.activeContent().instances[first];
    other.at = Transform::translation({500, 0, 0}) * Transform::rotation({}, Z_AXIS, 0.5) * Transform::scaling({}, {2, 1.5, -1});
    const Id second = document.active().instances.add(other);
    document.commit();
    const auto corner = [&](Id i, Vec3 of) { // of the box from 0 to 1
        const Instance& one = document.activeContent().instances[i];
        const Box box = document.model().bounds(one.definition);
        return one.at.point(box.low + Vec3{box.size().x * of.x, box.size().y * of.y, box.size().z * of.z});
    };
    const Vec3 a = corner(first, {1, 1, 1}), b = corner(second, {1, 0, 1});
    document.select({{Entity::Kind::Instance, first}});
    EXPECT_FALSE(commands::canScaleDefinition(document)) << "it is as it was made";
    EXPECT_TRUE(commands::canMakeUnique(document));
    document.select({{Entity::Kind::Instance, second}});
    ASSERT_TRUE(commands::canScaleDefinition(document));
    commands::scaleDefinition(document);
    EXPECT_FALSE(commands::canScaleDefinition(document));
    const Definition& kind = document.model().definition(document.activeContent().instances[second].definition);
    EXPECT_TRUE(same(kind.mesh.bounds().size(), {200, 120, 60}, 1e-6));
    EXPECT_TRUE(kind.mesh.problems().empty());
    EXPECT_TRUE(same(corner(first, {1, 1, 1}), a, 1e-6)) << "all is seen as before";
    EXPECT_TRUE(same(corner(second, {1, 0, 1}), b, 1e-6));
    document.select({{Entity::Kind::Instance, first}});
    EXPECT_TRUE(commands::canResetScale(document));
}

TEST(Selecting, IsMarkedAgainWhenTheUserGoesOn)
{
    Hand hand;
    hand.box(100, 100, 100);
    hand.editor.selectAll();
    EXPECT_TRUE(hand.editor.isSelectionMarked());
    hand.editor.markSelection(false);
    EXPECT_FALSE(hand.editor.isSelectionMarked());
    hand.editor.document.select({});
    EXPECT_TRUE(hand.editor.isSelectionMarked());
    hand.editor.selectAll();
    hand.editor.markSelection(false);
    hand.click({50, 50, 100});
    EXPECT_TRUE(hand.editor.isSelectionMarked());
}

TEST(Soften, OfAGroupEverythingInside)
{
    Hand hand;
    hand.box(100, 80, 60);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Group);
    const Id outer = commands::makeInstance(document, Definition::Kind::Group);
    document.select({{Entity::Kind::Instance, outer}});
    commands::soften(document, 2, true, false);
    int soft = 0;
    for (const Id d : document.model().definitions.ids())
        for (const Mesh& mesh = document.model().definition(d).mesh; const Id e : mesh.edges.ids())
            soft += mesh.edges[e].soft ? 1 : 0;
    EXPECT_EQ(soft, 12);
    document.undo();
    EXPECT_EQ(document.undoName(), "Make Group");
}

TEST(Reshape, ACircleGetsAnotherSizeAndMoreSegments)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.use(ToolKind::Rectangle);
    hand.click({0, 0, 0});
    hand.move({150, 100, 0});
    ASSERT_TRUE(hand.type("200,200"));
    hand.use(ToolKind::Circle);
    hand.click({100, 100, 0});
    hand.move({130, 100, 0});
    ASSERT_TRUE(hand.type("40"));
    ASSERT_EQ(hand.mesh().faces.size(), 2U);
    const Id curve = *hand.mesh().curves.ids().begin();
    Id disc = NONE;
    for (const Id f : hand.mesh().faces.ids())
        if (hand.mesh().faces[f].outer.size() == 24)
            disc = f;
    const Vec3 normal = hand.mesh().faces[disc].plane.normal;
    const Id red = commands::addMaterial(document, {"Red", {200, 0, 0, 255}, "", 0, 0});
    commands::paint(document, {{Entity::Kind::Face, disc}}, red);
    ASSERT_TRUE(commands::canReshape(document, curve));
    ASSERT_TRUE(commands::reshape(document, curve, 60, 48));
    EXPECT_TRUE(hand.mesh().problems().empty());
    EXPECT_EQ(hand.mesh().edges.size(), 52U);
    ASSERT_EQ(hand.mesh().faces.size(), 2U);
    for (const Id f : hand.mesh().faces.ids())
    {
        const Face& face = hand.mesh().faces[f];
        EXPECT_GT(dot(face.plane.normal, normal), 0.99);
        EXPECT_EQ(face.look.front == red || face.look.back == red, face.outer.size() == 48);
    }
    const Id now = hand.mesh().edges[document.selection().begin()->id].curve;
    EXPECT_NEAR(hand.mesh().curves[now].radius, 60, 1e-9);
    EXPECT_EQ(document.selection().size(), 48U);
    EXPECT_FALSE(commands::reshape(document, now, 60, 2));
    hand.editor.undo();
    hand.editor.undo();
    EXPECT_EQ(hand.mesh().edges.size(), 28U);
    // As a part of a body it stays as it is.
    document.begin("Pull");
    (void)document.mesh().pushPull(disc, 50);
    document.commit();
    for (const Id c : hand.mesh().curves.ids())
        EXPECT_FALSE(commands::canReshape(document, c));
}

TEST(Reshape, AnArcGetsAnotherRadius)
{
    for (const double bulge : {20.0, 90.0}) // less and more than a half circle
    {
        Hand hand;
        Document& document = hand.editor.document;
        hand.use(ToolKind::Arc);
        hand.click({0, 0, 0});
        hand.click({100, 0, 0});
        hand.move({50, 40, 0});
        ASSERT_TRUE(hand.type(std::to_string(static_cast<int>(bulge))));
        const auto edges = [&] {
            const auto all = hand.mesh().edges.ids().list();
            return std::set<Id>(all.begin(), all.end());
        };
        const double before = commands::lengthOf(hand.mesh(), edges());
        EXPECT_FALSE(commands::reshape(document, *hand.mesh().curves.ids().begin(), 49, 12)) << "less than half of what is between the ends";
        ASSERT_TRUE(commands::reshape(document, *hand.mesh().curves.ids().begin(), 80, 12));
        EXPECT_TRUE(hand.mesh().problems().empty());
        const Curve& now = hand.mesh().curves[*hand.mesh().curves.ids().begin()];
        EXPECT_NEAR(now.radius, 80, 1e-9);
        EXPECT_NE(hand.mesh().findVertex({0, 0, 0}), NONE);
        EXPECT_NE(hand.mesh().findVertex({100, 0, 0}), NONE);
        double top = 0;
        for (const Id v : hand.mesh().vertices.ids())
        {
            EXPECT_NEAR(distance(hand.mesh().vertices[v].position, now.center), 80, 1e-6);
            top = std::max(top, hand.mesh().vertices[v].position.y);
        }
        const double rest = std::sqrt(80.0 * 80 - 50 * 50), half = std::asin(50.0 / 80);
        EXPECT_NEAR(top, bulge > 50 ? 80 + rest : 80 - rest, 1e-6) << "on the same side, and as much of a circle";
        const double after = commands::lengthOf(hand.mesh(), edges());
        EXPECT_NEAR(after, 160 * (bulge > 50 ? std::numbers::pi - half : half), 1e-6);
        EXPECT_NE(before, after);
    }
}

TEST(Stretch, AFreeEdgeGetsAnotherLength)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.use(ToolKind::Line);
    hand.click({0, 0, 0});
    hand.click({100, 0, 0});
    hand.press(Key::Escape);
    const Id edge = *hand.mesh().edges.ids().begin();
    ASSERT_TRUE(commands::canStretch(document, edge));
    EXPECT_FALSE(commands::stretch(document, edge, 0));
    ASSERT_TRUE(commands::stretch(document, edge, 250));
    EXPECT_TRUE(hand.mesh().problems().empty());
    EXPECT_NE(hand.mesh().findVertex({0, 0, 0}), NONE);
    EXPECT_NE(hand.mesh().findVertex({250, 0, 0}), NONE);
    EXPECT_EQ(document.selection().size(), 1U);
    hand.editor.undo();
    EXPECT_NE(hand.mesh().findVertex({100, 0, 0}), NONE);
    // What bounds a face or is held at both ends stays.
    Hand other;
    other.box(100, 100, 50);
    for (const Id e : other.mesh().edges.ids())
        EXPECT_FALSE(commands::canStretch(other.editor.document, e));
}

TEST(Reshape, AnArcKeepsItsEnds)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.use(ToolKind::Arc);
    hand.click({0, 0, 0});
    hand.click({100, 0, 0});
    hand.move({50, 40, 0});
    ASSERT_TRUE(hand.type("30"));
    const Id curve = *hand.mesh().curves.ids().begin();
    const double radius = hand.mesh().curves[curve].radius;
    ASSERT_TRUE(commands::reshape(document, curve, radius, 5));
    EXPECT_TRUE(hand.mesh().problems().empty());
    EXPECT_EQ(hand.mesh().edges.size(), 5U);
    EXPECT_NE(hand.mesh().findVertex({0, 0, 0}), NONE);
    EXPECT_NE(hand.mesh().findVertex({100, 0, 0}), NONE);
    const Vec3 center = hand.mesh().curves[*hand.mesh().curves.ids().begin()].center;
    for (const Id v : hand.mesh().vertices.ids())
        EXPECT_NEAR(distance(hand.mesh().vertices[v].position, center), radius, 1e-6);
}

TEST(Divide, FollowsTheMouse)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    const Id edge = hand.mesh().findEdge(hand.mesh().findVertex({0, 0, 80}), hand.mesh().findVertex({200, 0, 80}));
    document.select({{Entity::Kind::Edge, edge}});
    hand.use(ToolKind::Divide);
    hand.move({100, 0, 80});
    EXPECT_EQ(hand.editor.tool().measure(), "2");
    EXPECT_EQ(hand.editor.overlay().dots.size(), 3U);
    hand.move({150, 0, 80});
    EXPECT_GE(std::stoi(hand.editor.tool().measure()), 4);
    ASSERT_FALSE(hand.type("1"));
    ASSERT_TRUE(hand.type("5"));
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::Select);
    EXPECT_EQ(hand.mesh().edges.size(), 16U);
    EXPECT_NE(hand.mesh().findVertex({40, 0, 80}), NONE);
    EXPECT_EQ(document.selection().size(), 1U);
    EXPECT_TRUE(hand.mesh().problems().empty());
    // Escape leaves everything as it is.
    hand.use(ToolKind::Divide);
    hand.press(Key::Escape);
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::Select);
    EXPECT_EQ(hand.mesh().edges.size(), 16U);
}

TEST(Divide, MakesArcsOfACircle)
{
    for (const int parts : {2, 3, 5, 7, 12, 40})
    {
        SCOPED_TRACE(parts);
        Hand hand;
        hand.use(ToolKind::Circle);
        hand.click({0, 0, 0});
        hand.move({100, 0, 0});
        ASSERT_TRUE(hand.type("100"));
        Document& document = hand.editor.document;
        Selection all;
        for (const Id e : hand.mesh().edges.ids())
            all.insert({Entity::Kind::Edge, e});
        const std::size_t segments = all.size();
        document.select(all);
        ASSERT_TRUE(commands::divideLine(document, parts));
        const Mesh& mesh = hand.mesh();
        EXPECT_TRUE(mesh.problems().empty());
        EXPECT_EQ(mesh.faces.size(), 1U);
        EXPECT_EQ(mesh.edges.size() % static_cast<std::size_t>(parts), 0U);
        const std::size_t each = mesh.edges.size() / static_cast<std::size_t>(parts);
        EXPECT_EQ(mesh.curves.size(), each > 1 ? static_cast<std::size_t>(parts) : 0U);
        EXPECT_EQ(document.selection().size(), each);
        if (segments % static_cast<std::size_t>(parts) == 0)
        {
            EXPECT_EQ(mesh.edges.size(), segments);
        }
        for (const Id c : mesh.curves.ids())
        {
            EXPECT_EQ(mesh.curves[c].kind, Curve::Kind::Arc);
            EXPECT_EQ(mesh.curves[c].segments, static_cast<int>(each));
        }
        for (const Id v : mesh.vertices.ids())
            EXPECT_NEAR(length(mesh.position(v)), 100, 1e-6);
        // It is one step.
        hand.editor.undo();
        EXPECT_EQ(hand.mesh().edges.size(), segments);
        EXPECT_EQ(hand.mesh().curves.size(), 1U);
    }
}

TEST(Divide, KeepsAPolygonAsItIs)
{
    Hand hand;
    hand.use(ToolKind::Polygon);
    ASSERT_TRUE(hand.type("6s"));
    hand.click({0, 0, 0});
    hand.move({100, 0, 0});
    ASSERT_TRUE(hand.type("100"));
    const double area = hand.mesh().area(*hand.mesh().faces.ids().begin());
    Selection all;
    for (const Id e : hand.mesh().edges.ids())
        all.insert({Entity::Kind::Edge, e});
    hand.editor.document.select(all);
    ASSERT_TRUE(commands::divideLine(hand.editor.document, 4));
    EXPECT_TRUE(hand.mesh().problems().empty());
    EXPECT_EQ(hand.mesh().edges.size(), 8U); // two sides have got a corner in their middle
    EXPECT_EQ(hand.mesh().curves.size(), 4U);
    EXPECT_NEAR(hand.mesh().area(*hand.mesh().faces.ids().begin()), area, 1e-6);
}

TEST(Surroundings, OthersOfTheOpenComponentAreToldFromTheRest)
{
    Hand hand;
    hand.box(100, 100, 50);
    hand.editor.selectAll();
    Document& document = hand.editor.document;
    commands::NewComponent wanted = commands::suggestComponent(document);
    wanted.replaces = true;
    commands::makeComponent(document, wanted);
    const Selection chosen = document.selection();
    ASSERT_EQ(chosen.size(), 1U);
    const Id first = chosen.begin()->id;
    // Another one of the same kind, and a lonely line.
    document.begin("Copy");
    Instance copy = document.active().instances[first];
    copy.at.t += Vec3{300, 0, 0};
    const Id second = document.active().instances.add(copy);
    (void)document.mesh().addPath({{0, 300, 0}, {100, 300, 0}});
    document.commit();
    document.open(first);
    ASSERT_EQ(document.path().size(), 1U);
    int active = 0, similar = 0, rest = 0;
    const auto count = [&](const Place& place) { ++(place.where == Place::Where::Active ? active : place.similar ? similar : rest); };
    Surroundings around;
    walk(document, hand.editor.camera(), around, count);
    EXPECT_EQ(active, 1);
    EXPECT_EQ(similar, 1);
    EXPECT_EQ(rest, 1) << "the model itself";
    around.hideSimilar = true;
    active = similar = rest = 0;
    walk(document, hand.editor.camera(), around, count);
    EXPECT_EQ(similar, 0);
    EXPECT_EQ(rest, 1);
    // The axes of components are shown where these are.
    document.close();
    const std::size_t lines = hand.editor.overlay().lines.size();
    hand.editor.surroundings.componentAxes = true;
    EXPECT_EQ(hand.editor.overlay().lines.size(), lines + 12);
    document.begin("Hide");
    document.active().instances[second].hidden = true;
    document.commit();
    EXPECT_EQ(hand.editor.overlay().lines.size(), lines + 6);
}

TEST(Zoom, ASectionPlaneAndAPointAreSeenFromSomeDistance)
{
    Hand hand;
    Document& document = hand.editor.document;
    document.begin("Things");
    Section section;
    section.plane = Plane::through({50, 50, 50}, {1, 0, 0});
    section.center = {50, 50, 50};
    section.size = 400;
    const Id s = document.active().sections.add(section);
    Guide point;
    point.point = {20, 30, 0};
    const Id g = document.active().guides.add(point);
    document.commit();
    const Box plane = boundsOf(document, {{Entity::Kind::Section, s}});
    EXPECT_NEAR(plane.size().y, 400, 1e-6);
    EXPECT_NEAR(plane.size().z, 400, 1e-6);
    hand.editor.zoomTo(plane);
    EXPECT_GT(distance(hand.editor.camera().eye, section.center), 400);
    const double before = distance(hand.editor.camera().eye, point.point);
    hand.editor.zoomTo(boundsOf(document, {{Entity::Kind::Guide, g}}));
    const double after = distance(hand.editor.camera().eye, point.point);
    EXPECT_GT(after, before * 0.02);
    EXPECT_LT(after, before * 0.5);
    const auto pixel = hand.editor.projection().toPixel(point.point);
    ASSERT_TRUE(pixel);
    EXPECT_NEAR(pixel->x, 500, 1);
    EXPECT_NEAR(pixel->y, 400, 1);
}
