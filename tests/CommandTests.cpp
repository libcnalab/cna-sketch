// SPDX-License-Identifier: MIT
#include "Hand.hpp"
#include "core/File.hpp"

using namespace sketch;

namespace
{
    void expectSound(const Document& document)
    {
        for (const Id d : document.model().definitions.ids())
            for (const auto& problem : document.model().definition(d).mesh.problems())
                ADD_FAILURE() << problem;
    }
    Id onlyInstance(const Document& document) { return *document.activeContent().instances.ids().begin(); }
}

TEST(Commands, AGroupAndBack)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    const Id made = commands::makeInstance(document, Definition::Kind::Group);
    ASSERT_NE(made, NONE);
    EXPECT_TRUE(hand.mesh().empty());
    EXPECT_TRUE(document.isSelected({Entity::Kind::Instance, made}));
    EXPECT_NEAR(document.model().bounds().high.x, 200, 1e-9);
    // Geometry in a group does not stick to geometry outside.
    hand.use(ToolKind::Select);
    hand.doubleClick({100, 50, 80});
    EXPECT_EQ(document.path().size(), 1U);
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    hand.press(Key::Escape);
    EXPECT_TRUE(document.path().empty());
    commands::explode(document);
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    EXPECT_TRUE(document.activeContent().instances.empty());
    EXPECT_EQ(document.model().definitions.size(), 1U) << "the content of a group goes with it";
    hand.editor.undo();
    EXPECT_EQ(document.model().definitions.size(), 2U);
    expectSound(document);
}

TEST(Commands, AnEdgeOfAFaceOutsideStays)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    hand.use(ToolKind::Select);
    hand.doubleClick({100, 50, 80}); // the top with its edges
    ASSERT_EQ(document.selection().size(), 5U);
    commands::makeInstance(document, Definition::Kind::Group);
    EXPECT_EQ(hand.mesh().faces.size(), 5U);
    EXPECT_EQ(hand.mesh().edges.size(), 12U);
    EXPECT_EQ(document.model().definition(document.activeContent().instances[onlyInstance(document)].definition).mesh.edges.size(), 4U);
    expectSound(document);
}

TEST(Commands, ComponentsShareWhatGroupsDoNot)
{
    for (const auto kind : {Definition::Kind::Group, Definition::Kind::Component})
    {
        Hand hand;
        hand.box(100, 100, 50);
        Document& document = hand.editor.document;
        hand.editor.selectAll();
        const Id first = commands::makeInstance(document, kind, "Block");
        hand.use(ToolKind::Move);
        hand.press(Key::Ctrl, {.ctrl = true});
        hand.click({0, 0, 0});
        hand.move({-150, 0, 0});
        ASSERT_TRUE(hand.type("300"));
        ASSERT_EQ(document.activeContent().instances.size(), 2U);
        const auto definitionOf = [&](Id i) { return document.activeContent().instances[i].definition; };
        const auto all = document.activeContent().instances.ids().list();
        const Id second = all[0] == first ? all[1] : all[0];
        EXPECT_EQ(definitionOf(first) == definitionOf(second), kind == Definition::Kind::Component);
        if (kind != Definition::Kind::Component)
            continue;
        document.select({{Entity::Kind::Instance, second}});
        commands::makeUnique(document);
        EXPECT_NE(definitionOf(first), definitionOf(second));
        EXPECT_EQ(document.model().definition(definitionOf(second)).name, "Block#1");
    }
}

TEST(Commands, CopyAndPasteIntoAnotherModel)
{
    Hand hand;
    hand.box(100, 100, 50);
    Document& document = hand.editor.document;
    const Id red = commands::addMaterial(document, {"Red", {200, 0, 0, 255}, "", 1000, 1000});
    hand.editor.paint = red;
    hand.use(ToolKind::PaintBucket);
    hand.click({50, 50, 50});
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Component, "Block");
    hand.editor.copySelection();
    document.replace(Model());
    hand.use(ToolKind::Select);
    ASSERT_TRUE(hand.editor.canPaste());
    hand.editor.paste();
    hand.move({30, 30, 0});
    hand.click({30, 30, 0});
    EXPECT_EQ(document.activeContent().instances.size(), 1U);
    EXPECT_NE(document.model().findMaterial("Red"), NONE);
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::Select);
    EXPECT_NEAR(document.model().bounds().low.x, 30, 1.5);
    hand.editor.pasteInPlace();
    EXPECT_EQ(document.model().definitions.size(), 2U) << "the same component is there once";
    EXPECT_NEAR(document.model().bounds().low.x, 0, 1e-9);
    hand.editor.undo();
    hand.editor.undo();
    EXPECT_TRUE(document.model().root().empty());
}

TEST(Commands, PastingCanBeCalledOff)
{
    Hand hand;
    hand.box(100, 100, 50);
    hand.editor.selectAll();
    hand.editor.copySelection();
    hand.editor.paste();
    hand.move({150, 30, 0});
    hand.press(Key::Escape);
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    EXPECT_FALSE(hand.editor.document.isRunning());
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::Select);
}

TEST(Commands, HideAndLock)
{
    Hand hand;
    hand.box(100, 100, 50);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    const Id made = commands::makeInstance(document, Definition::Kind::Group);
    commands::setLocked(document, true);
    hand.editor.deleteSelection();
    EXPECT_TRUE(document.activeContent().instances.has(made)) << "locked";
    commands::setHidden(document, true);
    EXPECT_FALSE(hand.editor.view().pick(hand.at({50, 50, 50})));
    commands::showAll(document);
    EXPECT_TRUE(hand.editor.view().pick(hand.at({50, 50, 50})));
}

TEST(Commands, SoftEdgesMakeASurface)
{
    Hand hand;
    hand.use(ToolKind::Polygon);
    hand.type("12s");
    hand.click({0, 0, 0});
    hand.move({50, 0, 0});
    hand.type("60");
    hand.use(ToolKind::PushPull);
    hand.click({0, 0, 0});
    hand.move({0, 0, 40});
    hand.type("80");
    ASSERT_EQ(hand.mesh().faces.size(), 14U);
    hand.editor.selectAll();
    commands::soften(hand.editor.document, 0.6, true, false);
    int soft = 0;
    for (const Id e : hand.mesh().edges.ids())
        soft += hand.mesh().edges[e].soft ? 1 : 0;
    EXPECT_EQ(soft, 12) << "those of the wall, not those around the top and the bottom";
    commands::soften(hand.editor.document, 0, true, false);
}

TEST(Commands, FlipTurnsABodyRound)
{
    Hand hand;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Move);
    hand.click({200, 50, 80});
    hand.press(Key::Up);
    hand.move({200, 50, 120});
    hand.type("40"); // a slope
    hand.editor.selectAll();
    commands::flip(hand.editor.document, 0, hand.editor.axes());
    EXPECT_NE(hand.mesh().findVertex({0, 0, 120}), NONE);
    EXPECT_EQ(hand.mesh().findVertex({200, 0, 120}), NONE);
    EXPECT_GT(hand.mesh().volume(), 0);
    expectSound(hand.editor.document);
}

TEST(Commands, LayersKeepWhatIsOnThem)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    const Id layer = commands::addLayer(document);
    hand.editor.selectAll();
    commands::moveToLayer(document, layer);
    Layer hidden = document.model().layers[layer];
    hidden.visible = false;
    commands::changeLayer(document, layer, hidden);
    EXPECT_FALSE(hand.editor.view().pick(hand.at({100, 50, 80})));
    commands::removeLayer(document, layer, false);
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    EXPECT_TRUE(hand.editor.view().pick(hand.at({100, 50, 80})));
    hand.editor.undo();
    commands::removeLayer(document, layer, true);
    EXPECT_TRUE(hand.mesh().empty());
}

TEST(Commands, MaterialsGoWithTheirPictures)
{
    Document document;
    const Id a = commands::addMaterial(document, {"Brick", {}, "brick.png", 200, 100}, {1, 2, 3});
    const Id b = commands::addMaterial(document, {"Brick", {}, "other.png", 200, 100}, {1, 2, 3});
    EXPECT_EQ(document.model().textures.size(), 1U);
    EXPECT_EQ(document.model().materials[b].name, "Brick#1");
    commands::removeMaterial(document, a);
    commands::purge(document);
    EXPECT_TRUE(document.model().materials.empty());
    EXPECT_TRUE(document.model().textures.empty());
}

TEST(Commands, ScenesKeepTheViewWithoutSteps)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    const Id layer = commands::addLayer(document);
    const Scene all = commands::sceneOf(document, hand.editor.camera(), "All");
    commands::change(document, "X-ray", [&](Model& model) {
        model.style.xray = true;
        model.layers[layer].visible = false;
    });
    const Scene other = commands::sceneOf(document, hand.editor.camera(), "Other");
    const std::string last = document.undoName();
    commands::show(document, all);
    EXPECT_FALSE(document.model().style.xray);
    EXPECT_TRUE(document.model().layers[layer].visible);
    commands::show(document, other);
    EXPECT_TRUE(document.model().style.xray);
    EXPECT_FALSE(document.model().layers[layer].visible);
    EXPECT_EQ(document.undoName(), last);
}

TEST(MarkTools, PaintsBothSides)
{
    Hand hand;
    hand.use(ToolKind::Rectangle);
    hand.click({0, 0, 0});
    hand.move({100, 80, 0});
    hand.type("100,80");
    Document& document = hand.editor.document;
    const Id blue = commands::addMaterial(document, {"Blue", {0, 0, 200, 255}, "", 1000, 1000});
    hand.editor.paint = blue;
    hand.use(ToolKind::PaintBucket);
    hand.click({50, 40, 0});
    const FaceLook& look = hand.mesh().faces[*hand.mesh().faces.ids().begin()].look;
    EXPECT_EQ(look.back, blue) << "from above one sees the back of a face on the ground";
    EXPECT_EQ(look.front, NONE);
    hand.editor.paint = NONE;
    hand.editor.mouseDown(hand.at({50, 40, 0}), {.alt = true});
    EXPECT_EQ(hand.editor.paint, blue);
}

TEST(MarkTools, PaintingTellsWhyNothingIsSeen)
{
    Hand hand;
    hand.box(100, 100, 50);
    Document& document = hand.editor.document;
    hand.use(ToolKind::PaintBucket);
    EXPECT_NE(hand.editor.tool().status().find("Choose a material"), std::string::npos);
    const auto told = [&] {
        hand.messages.clear();
        hand.click({50, 50, 50});
        return hand.messages.empty() ? std::string() : hand.messages.back();
    };
    EXPECT_NE(told().find("No material is chosen"), std::string::npos);

    const Id red = commands::addMaterial(document, {"Red", {200, 0, 0, 255}, "", 1000, 1000});
    const Id blue = commands::addMaterial(document, {"Blue", {0, 0, 200, 255}, "", 1000, 1000});
    hand.editor.paint = red;
    EXPECT_EQ(told(), "");
    document.adjust([](Model& m) { m.style.faces = Style::Faces::HiddenLine; });
    EXPECT_NE(told().find("Face Style"), std::string::npos);
    document.adjust([](Model& m) { m.style.faces = Style::Faces::Textured; });

    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Group, "");
    hand.editor.paint = blue;
    EXPECT_NE(told().find("of its own"), std::string::npos);
    EXPECT_EQ(document.activeContent().instances[*document.activeContent().instances.ids().begin()].material, blue);
}

TEST(MarkTools, DimensionTextAndSection)
{
    Hand hand;
    hand.box(200, 100, 80);
    const Document& document = hand.editor.document;
    hand.use(ToolKind::Dimension);
    hand.click({80, 0, 0}); // on the edge
    hand.click({80, -60, 0});
    ASSERT_EQ(document.activeContent().dimensions.size(), 1U);
    const Dimension& dimension = document.activeContent().dimensions[0];
    EXPECT_EQ(textOf(dimension, {}, document.model().units), "200 mm");
    EXPECT_GT(length(dimension.offset), 20);
    EXPECT_NEAR(dimension.offset.x, 0, 1e-9);
    hand.use(ToolKind::Text);
    hand.click({130, 40, 80});
    hand.click({160, 40, 140});
    ASSERT_EQ(document.activeContent().notes.size(), 1U);
    EXPECT_EQ(document.activeContent().notes[0].text, formatArea(200 * 100, document.model().units));
    hand.use(ToolKind::SectionPlane);
    hand.press(Key::Right);
    hand.click({100, 0, 40});
    ASSERT_EQ(document.activeContent().sections.size(), 1U);
    EXPECT_TRUE(document.activeContent().sections[0].active);
    EXPECT_TRUE(parallel(document.activeContent().sections[0].plane.normal, X_AXIS));
    // What is cut away cannot be picked.
    hand.use(ToolKind::Select);
    const auto hit = hand.editor.view().faceAt(hand.at({195, 5, 80}));
    EXPECT_TRUE(!hit || hit->point.x < 101) << "x " << (hit ? hit->point.x : 0);
    commands::activateSection(hand.editor.document, NONE);
    EXPECT_FALSE(document.activeContent().sections[0].active);
}

TEST(File, KeepsWhatTheCommandsMake)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    commands::addLayer(document);
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Component, "Block", "A block", true);
    commands::change(document, "Scene", [&](Model& model) { model.scenes.push_back(commands::sceneOf(document, hand.editor.camera(), "One")); });
    const file::Contents back = file::read(file::write({document.model(), hand.editor.camera(), {}}));
    EXPECT_EQ(back.model.definitions.size(), 2U);
    const Definition& block = back.model.definition(back.model.root().instances[0].definition);
    EXPECT_EQ(block.name, "Block");
    EXPECT_TRUE(block.facesCamera);
    EXPECT_EQ(block.mesh.faces.size(), 6U);
    ASSERT_EQ(back.model.scenes.size(), 1U);
    EXPECT_EQ(back.model.scenes[0].camera, hand.editor.camera());
}
