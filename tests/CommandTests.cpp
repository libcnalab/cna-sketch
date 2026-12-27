// SPDX-License-Identifier: MIT
#include "tools/SolidTools.hpp"
#include "Hand.hpp"
#include "core/Edit.hpp"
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

TEST(Commands, SuggestsWhatANewComponentIsLike)
{
    Hand hand;
    hand.box(100, 100, 50);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    EXPECT_TRUE(commands::suggestComponent(document).replaces);
    EXPECT_EQ(commands::suggestComponent(document).glue, Definition::Glue::None);

    // The top of a box belongs to its sides, too: they keep it, and there is a component besides.
    const Mesh& mesh = document.activeContent().mesh;
    Selection top;
    for (const Id f : mesh.faces.ids())
        if (dot(mesh.faces[f].plane.normal, Z_AXIS) > 0.999)
            top.insert({Entity::Kind::Face, f});
    ASSERT_EQ(top.size(), 1U);
    document.select(top);
    commands::NewComponent wanted = commands::suggestComponent(document);
    EXPECT_FALSE(wanted.replaces);
    const std::size_t before = document.model().definitions.size(), faces = mesh.faces.size();
    EXPECT_EQ(commands::makeComponent(document, wanted), NONE);
    EXPECT_EQ(document.model().definitions.size(), before + 1);
    EXPECT_EQ(document.activeContent().mesh.faces.size(), faces);
    EXPECT_EQ(document.activeContent().instances.size(), 0U);
    document.undo();
    EXPECT_EQ(document.model().definitions.size(), before);

    // What lies within it opens it.
    hand.use(ToolKind::Rectangle);
    hand.click({20, 20, 50});
    hand.click({70, 60, 50});
    Selection inner;
    for (const Id f : document.activeContent().mesh.faces.ids())
        if (const Box b = document.activeContent().mesh.faceBounds(f); std::abs(b.size().x - 50) < 1e-6 && b.size().z < 1e-6)
            inner.insert({Entity::Kind::Face, f});
    ASSERT_EQ(inner.size(), 1U);
    document.select(inner);
    wanted = commands::suggestComponent(document);
    EXPECT_TRUE(wanted.replaces);
    EXPECT_TRUE(wanted.cutsOpening);
    EXPECT_EQ(wanted.glue, Definition::Glue::Any);
}

TEST(Commands, AComponentWithAxesOfItsOwn)
{
    Hand hand;
    hand.box(100, 100, 50);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    commands::NewComponent wanted = commands::suggestComponent(document);
    EXPECT_LT(distance(commands::axesOfNew(document, wanted).t, {0, 0, 0}), 1e-9);
    // The tool only tells where they are to go.
    std::optional<Transform> at;
    hand.editor.use(std::make_unique<AxesTool>(hand.editor, commands::axesOfNew(document, wanted), [&](const std::optional<Transform>& t) { at = t; }), ToolKind::Axes);
    hand.click({100, 100, 50});
    hand.click({0, 100, 50});
    hand.click({0, 0, 50});
    ASSERT_TRUE(at.has_value());
    EXPECT_TRUE(document.model().axes == Transform{});
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::Select);
    ASSERT_FALSE(document.selection().empty());
    wanted.axes = at;
    const Id made = commands::makeComponent(document, wanted);
    ASSERT_NE(made, NONE);
    const Instance& instance = document.activeContent().instances[made];
    EXPECT_LT(distance(instance.at.t, {100, 100, 50}), 1e-9);
    EXPECT_LT(distance(instance.at.x, -X_AXIS), 1e-9);
    const Box box = document.model().bounds(instance.definition);
    EXPECT_LT(distance(box.low, {0, 0, -50}), 1e-6);
    EXPECT_LT(distance(box.high, {100, 100, 0}), 1e-6);
    EXPECT_TRUE(document.model().definition(instance.definition).mesh.problems().empty());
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
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::Move);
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
    EXPECT_TRUE(hand.editor.view().pick(hand.at({50, 50, 50}))) << "not hidden either";
    EXPECT_EQ(commands::makeInstance(document, Definition::Kind::Group), NONE) << "nor a part of something";
    commands::setLocked(document, false);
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
    commands::removeLayers(document, {layer}, 0);
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    EXPECT_TRUE(hand.editor.view().pick(hand.at({100, 50, 80})));
    hand.editor.undo();
    commands::removeLayers(document, {layer}, NONE);
    EXPECT_TRUE(hand.mesh().empty());
}

TEST(Commands, AGroupGetsAName)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    const Id box = commands::makeInstance(document, Definition::Kind::Group);
    commands::renameInstance(document, box, "Chest");
    EXPECT_EQ(document.activeContent().instances[box].name, "Chest");
    EXPECT_EQ(document.undoName(), "Rename");
    hand.editor.undo();
    commands::renameInstance(document, box, "");
    commands::renameInstance(document, box + 7, "Nobody");
    EXPECT_EQ(document.undoName(), "Make Group") << "nothing has changed";
}

TEST(Commands, SeveralLayersAtOnce)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    const Id walls = commands::addLayer(document), roof = commands::addLayer(document), all = commands::addLayer(document);
    hand.editor.selectAll();
    commands::moveToLayer(document, walls);
    const Id top = *document.selected(Entity::Kind::Face).begin();
    document.select({{Entity::Kind::Face, top}});
    commands::moveToLayer(document, roof);
    commands::activateLayer(document, all);
    commands::showLayers(document, {walls, roof, all}, false);
    EXPECT_FALSE(document.model().layers[walls].visible);
    EXPECT_FALSE(document.model().layers[roof].visible);
    EXPECT_TRUE(document.model().layers[all].visible) << "the one that is drawn on";
    hand.editor.undo();
    EXPECT_TRUE(document.model().layers[walls].visible);
    EXPECT_TRUE(document.model().layers[roof].visible) << "it is one step";
    commands::removeLayers(document, {0, walls, roof}, walls);
    EXPECT_EQ(document.model().layers.size(), 4U) << "nothing can move to what goes";
    commands::removeLayers(document, {0, walls, roof}, all);
    EXPECT_EQ(document.model().layers.size(), 2U);
    EXPECT_EQ(hand.mesh().faces[top].look.layer, all);
    EXPECT_EQ(hand.mesh().faces.size(), 6U);
    commands::removeLayers(document, {all}, NONE);
    EXPECT_TRUE(hand.mesh().empty());
    EXPECT_EQ(document.model().activeLayer, 0U);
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

TEST(Commands, SeveralScenesTakeOverWhatIsWanted)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    commands::change(document, "Scenes", [&](Model& m) {
        for (const char* name : {"A", "B", "C"})
            m.scenes.push_back(commands::sceneOf(document, hand.editor.camera(), name));
    });
    const Camera before = hand.editor.camera();
    commands::change(document, "X-ray", [&](Model& m) {
        m.style.xray = true;
        m.shadows.shown = !m.shadows.shown;
    });
    hand.editor.zoom(0.5, {100, 100});
    commands::updateScenes(document, {0, 2}, hand.editor.camera(), {.camera = false, .shadows = false});
    const auto& scenes = document.model().scenes;
    EXPECT_TRUE(scenes[0].style.xray);
    EXPECT_FALSE(scenes[1].style.xray);
    EXPECT_TRUE(scenes[2].style.xray);
    EXPECT_NE(scenes[0].shadows.shown, document.model().shadows.shown);
    EXPECT_LT(distance(scenes[2].camera.eye, before.eye), 1e-9);
    EXPECT_EQ(scenes[2].name, "C");
    commands::updateScenes(document, {1}, hand.editor.camera(), {});
    EXPECT_LT(distance(scenes[1].camera.eye, hand.editor.camera().eye), 1e-9);
    commands::removeScenes(document, {0, 2});
    ASSERT_EQ(document.model().scenes.size(), 1U);
    EXPECT_EQ(document.model().scenes[0].name, "B");
    hand.editor.undo();
    EXPECT_EQ(document.model().scenes.size(), 3U);
}

TEST(Commands, RegroupingLeavesThingsInTheirPlace)
{
    Document document;
    // A group that is turned and moved, with another one in it, and one beside it.
    Id outer = NONE, inner = NONE, beside = NONE;
    commands::change(document, "Groups", [&](Model& m) {
        const auto add = [&m](Definition::Kind kind) {
            Definition d;
            d.kind = kind;
            d.guides.add({{1, 2, 3}, {}});
            return m.definitions.add(std::make_shared<const Definition>(std::move(d)));
        };
        const Id a = add(Definition::Kind::Group), b = add(Definition::Kind::Group), c = add(Definition::Kind::Component);
        Definition content = m.definition(a);
        Instance one;
        one.definition = b;
        one.at = Transform::translation({10, 0, 0});
        inner = content.instances.add(one);
        m.definitions[a] = std::make_shared<const Definition>(std::move(content));
        Definition root = m.root();
        one.definition = a;
        one.at = Transform::translation({100, 200, 0}) * Transform::rotation({}, Z_AXIS, 1.0);
        outer = root.instances.add(one);
        one.definition = c;
        one.at = Transform::translation({-50, 0, 7}) * Transform::rotation({}, X_AXIS, 0.5);
        beside = root.instances.add(one);
        m.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
    });
    const auto worldOf = [&document](const std::vector<Id>& path) {
        Transform t;
        Id d = Model::ROOT;
        for (const Id i : path)
        {
            t = t * document.model().definition(d).instances[i].at;
            d = document.model().definition(d).instances[i].definition;
        }
        return t.point({1, 2, 3});
    };
    EXPECT_FALSE(commands::regroup(document, {outer}, {outer, inner}).empty()) << "it would contain itself";
    EXPECT_FALSE(commands::regroup(document, {outer}, {outer}).empty());
    EXPECT_FALSE(commands::regroup(document, {beside}, {}).empty()) << "it is there already";
    EXPECT_FALSE(commands::regroup(document, {}, {outer}).empty());
    EXPECT_FALSE(commands::regroup(document, {beside, 7}, {outer}).empty());

    const Vec3 was = worldOf({beside});
    ASSERT_EQ(commands::regroup(document, {beside}, {outer, inner}), "");
    EXPECT_EQ(document.model().root().instances.size(), 1U);
    ASSERT_EQ(document.path(), (std::vector<Id>{outer, inner}));
    const Id made = onlyInstance(document);
    EXPECT_TRUE(document.isSelected({Entity::Kind::Instance, made}));
    EXPECT_NEAR(distance(worldOf({outer, inner, made}), was), 0, 1e-9);
    // And out of everything.
    ASSERT_EQ(commands::regroup(document, {outer, inner, made}, {}), "");
    EXPECT_TRUE(document.path().empty());
    ASSERT_EQ(document.model().root().instances.size(), 2U);
    EXPECT_NEAR(distance(worldOf({document.selection().begin()->id}), was), 0, 1e-9);
    document.undo();
    document.undo();
    EXPECT_NEAR(distance(worldOf({beside}), was), 0, 1e-12);
    commands::change(document, "Lock", [&](Model& m) {
        Definition root = m.root();
        root.instances[outer].locked = true;
        m.definitions[Model::ROOT] = std::make_shared<const Definition>(std::move(root));
    });
    EXPECT_FALSE(commands::regroup(document, {beside}, {outer}).empty()) << "it is locked";
}

TEST(Commands, ScenesAreMovedAndRemoved)
{
    Document document;
    commands::change(document, "Scenes", [](Model& m) {
        for (const char* name : {"A", "B", "C"})
            m.scenes.emplace_back().name = name;
    });
    const auto names = [&document] {
        std::string all;
        for (const Scene& scene : document.model().scenes)
            all += scene.name;
        return all;
    };
    EXPECT_EQ(commands::moveScene(document, 0, true), 1U);
    EXPECT_EQ(names(), "BAC");
    EXPECT_EQ(commands::moveScene(document, 2, true), 2U);
    EXPECT_EQ(commands::moveScene(document, 0, false), 0U);
    EXPECT_EQ(names(), "BAC");
    EXPECT_EQ(commands::moveScene(document, 2, false), 1U);
    EXPECT_EQ(names(), "BCA");
    commands::removeScenes(document, {1});
    commands::removeScenes(document, {5});
    EXPECT_EQ(names(), "BA");
    document.undo();
    EXPECT_EQ(names(), "BCA");
}

TEST(Commands, ScenesKeepWhatIsHidden)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    const auto addScene = [&](const char* name) {
        commands::change(document, "Add Scene", [&](Model& m) {
            m.scenes.push_back(commands::sceneOf(document, hand.editor.camera(), name));
            commands::keepHidden(m, m.scenes.size() - 1);
        });
    };
    const auto hiddenEdges = [&] {
        int count = 0;
        const Mesh& mesh = document.activeContent().mesh;
        for (const Id e : mesh.edges.ids())
            count += mesh.edges[e].hidden ? 1 : 0;
        return count;
    };
    addScene("All");
    const Mesh& mesh = document.activeContent().mesh;
    Id top = NONE;
    for (const Id e : mesh.edges.ids())
        if (const auto [a, b] = mesh.ends(e); a.z > 79 && b.z > 79 && a.y < 1 && b.y < 1)
            top = e;
    ASSERT_NE(top, NONE);
    document.select({{Entity::Kind::Edge, top}});
    commands::setHidden(document, true);
    addScene("Without");
    const std::string last = document.undoName();
    commands::show(document, document.model().scenes[0]);
    EXPECT_EQ(hiddenEdges(), 0);
    commands::show(document, document.model().scenes[1]);
    EXPECT_EQ(hiddenEdges(), 1);
    EXPECT_EQ(document.undoName(), last);

    // An edge that is divided is hidden with both of its parts.
    commands::show(document, document.model().scenes[0]);
    hand.use(ToolKind::Line);
    hand.click({100, 0, 80});
    hand.click({100, 100, 80});
    hand.press(Key::Escape);
    commands::show(document, document.model().scenes[1]);
    EXPECT_EQ(hiddenEdges(), 2);

    // The file knows it, and so does a scene that has moved to another place.
    commands::change(document, "Move Scene", [](Model& m) { std::swap(m.scenes[0], m.scenes[1]); });
    commands::show(document, document.model().scenes[1]);
    EXPECT_EQ(hiddenEdges(), 0);
    file::Contents contents;
    contents.model = document.model();
    file::Contents again = file::read(file::write(contents));
    ASSERT_EQ(again.model.scenes.size(), 2U);
    EXPECT_TRUE(again.model.scenes[0].keepsHidden);
    document.replace(std::move(again.model));
    EXPECT_EQ(hiddenEdges(), 0);
    commands::show(document, document.model().scenes[0]);
    EXPECT_EQ(hiddenEdges(), 2);
    commands::show(document, document.model().scenes[1]);
    EXPECT_EQ(hiddenEdges(), 0);

    // What is pasted is seen in all of them.
    commands::show(document, document.model().scenes[0]);
    hand.editor.selectAll();
    const commands::Clip clip = commands::copy(document);
    commands::pasteInPlace(document, clip);
    commands::change(document, "Delete Scene", [](Model& m) { m.scenes.erase(m.scenes.begin()); });
    addScene("New");
    EXPECT_NE(document.model().scenes[0].mark, document.model().scenes[1].mark);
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

TEST(MarkTools, PaintsMoreAtOnce)
{
    Hand hand;
    hand.box(100, 100, 50);
    Document& document = hand.editor.document;
    document.begin("Beside");
    const Mesh::Drawing drawing = hand.editor.drawing();
    (void)document.mesh().addPath(std::vector<Vec3>{{150, 0, 0}, {200, 0, 0}, {200, 50, 0}, {150, 50, 0}}, true, drawing);
    document.commit();
    ASSERT_EQ(hand.mesh().faces.size(), 7U);
    const Id red = commands::addMaterial(document, {"Red", {200, 0, 0, 255}, "", 1000, 1000}), blue = commands::addMaterial(document, {"Blue", {0, 0, 200, 255}, "", 1000, 1000});
    hand.use(ToolKind::PaintBucket);
    const auto count = [&](Id material) { return std::ranges::count_if(hand.mesh().faces.ids().list(), [&](Id f) { return hand.mesh().faces[f].look.front == material; }); };
    // A red belt around the box parts its top from its bottom.
    hand.editor.paint = red;
    document.begin("Belt");
    for (const Id f : document.mesh().faces.ids().list())
        if (std::abs(document.mesh().faces[f].plane.normal.z) < 0.5)
            document.mesh().faces[f].look.front = red;
    document.commit();
    hand.editor.paint = blue;
    hand.click({50, 50, 50}, {.ctrl = true});
    EXPECT_EQ(count(blue), 1) << "the top alone";
    hand.editor.undo();
    hand.click({50, 50, 50}, {.shift = true, .ctrl = true});
    EXPECT_EQ(count(blue), 2) << "top and bottom";
    hand.editor.undo();
    hand.click({50, 50, 50}, {.shift = true});
    EXPECT_EQ(count(blue), 3) << "and what lies beside it";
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
    hand.move({150, 40, 120});
    ASSERT_EQ(document.activeContent().notes.size(), 1U) << "it is shown while it is placed";
    hand.move({160, 40, 140});
    EXPECT_EQ(document.activeContent().notes.size(), 1U);
    hand.press(Key::Escape);
    EXPECT_EQ(document.activeContent().notes.size(), 0U);
    EXPECT_EQ(document.undoName(), "Dimension");
    hand.click({130, 40, 80});
    hand.click({160, 40, 140});
    ASSERT_EQ(document.activeContent().notes.size(), 1U);
    EXPECT_EQ(document.undoName(), "Text");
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

TEST(MarkTools, ADimensionGoesWhereTheMouseGoes)
{
    Hand hand;
    hand.box(200, 100, 80);
    const auto placed = [&](Vec3 to) {
        hand.use(ToolKind::Dimension);
        hand.click({0, 0, 0});
        hand.click({200, 0, 0});
        hand.click(to);
        const auto& all = hand.editor.document.activeContent().dimensions;
        const Vec3 way = normalized(all[all.ids().list().back()].offset);
        hand.editor.undo();
        return way;
    };
    // The same line: onto the ground, down, and up before the wall.
    EXPECT_TRUE(same(placed({200, -60, 0}), {0, -1, 0}, 1e-3));
    EXPECT_TRUE(same(placed({200, 0, -60}), {0, 0, -1}, 1e-3));
    EXPECT_TRUE(same(placed({200, 0, 50}), {0, 0, 1}, 1e-3));
    EXPECT_TRUE(same(placed({60, 0, 40}), {0, 0, 1}, 1e-3)) << "not on the ground behind the wall";
}

TEST(MarkTools, DimensionsGoWithWhatTheyMeasure)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    const auto only = [&]() -> const Dimension& { return document.activeContent().dimensions[0]; };
    document.begin("Marks");
    document.active().dimensions.add({{200, 0, 0}, {200, 0, 80}, {50, 0, 0}, "", 0});
    document.active().notes.add({"Top", {60, 40, 80}, {10, 0, 60}, false, {}, 0});
    document.active().notes.add({"Edge", {60, 0, 0}, {0, -30, 0}, false, {}, 0});
    document.commit();
    Id top = NONE;
    for (const Id f : hand.mesh().faces.ids())
        if (hand.mesh().faces[f].plane.normal.z > 0.9)
            top = f;
    document.begin("Pull");
    top = pushPull(document, top, 40);
    document.commit();
    EXPECT_EQ(textOf(only(), {}, document.model().units), "120 mm");
    EXPECT_NEAR(document.activeContent().notes[0].anchor.z, 120, 1e-9);
    EXPECT_NEAR(document.activeContent().notes[1].anchor.z, 0, 1e-9);
    // Only the upper end is on the face; the line stays at a right angle and as far away.
    document.begin("Move");
    transformEntities(document, {{Entity::Kind::Face, top}}, Transform::translation({60, 0, 0}));
    document.commit();
    EXPECT_NEAR(only().b.x, 260, 1e-9);
    EXPECT_NEAR(only().a.x, 200, 1e-9);
    EXPECT_NEAR(dot(only().offset, only().b - only().a), 0, 1e-6);
    EXPECT_NEAR(length(only().offset), 50, 1e-6);
}

TEST(MarkTools, DimensionsGoWithAGroup)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Group, "");
    const Id group = *document.activeContent().instances.ids().begin();
    document.begin("Marks");
    document.active().dimensions.add({{0, 0, 0}, {200, 0, 0}, {0, -50, 0}, "about <>", 0});
    document.active().dimensions.add({{200, 100, 80}, {500, 100, 80}, {0, 50, 0}, "", 0});
    document.commit();
    document.begin("Move");
    transformEntities(document, {{Entity::Kind::Instance, group}}, Transform::translation({100, 0, 0}));
    document.commit();
    const Definition& d = document.activeContent();
    EXPECT_EQ(textOf(d.dimensions[0], {}, document.model().units), "about 200 mm");
    EXPECT_NEAR(d.dimensions[0].a.x, 100, 1e-9);
    EXPECT_EQ(textOf(d.dimensions[1], {}, document.model().units), "200 mm");
}

TEST(MarkTools, ADimensionIsSeenBeforeItIsPutDown)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.box(200, 100, 80);
    hand.use(ToolKind::Dimension);
    hand.move({100, 0, 0});
    EXPECT_EQ(hand.editor.overlay().hovered.size(), 1U) << "the edge that would be measured";
    hand.click({100, 0, 0});
    hand.move({100, -40, 0});
    ASSERT_EQ(document.activeContent().dimensions.size(), 1U);
    EXPECT_GT(length(document.activeContent().dimensions[0].offset), 10);
    hand.press(Key::Escape);
    EXPECT_EQ(document.activeContent().dimensions.size(), 0U);
    EXPECT_FALSE(document.isRunning());
    hand.click({100, 0, 0});
    hand.click({100, -40, 0});
    EXPECT_EQ(document.activeContent().dimensions.size(), 1U);
    document.undo();
    EXPECT_EQ(document.activeContent().dimensions.size(), 0U) << "it is one step";
}

TEST(MarkTools, RoundDimensions)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.use(ToolKind::Circle);
    hand.click({100, 100, 0});
    hand.move({130, 100, 0});
    ASSERT_TRUE(hand.type("40"));
    hand.use(ToolKind::Dimension);
    const double step = std::numbers::pi / 24;
    hand.click({100 + 40 * std::cos(step) * std::cos(step), 100 + 40 * std::cos(step) * std::sin(step), 0});
    hand.click({180, 100, 0});
    ASSERT_EQ(document.activeContent().dimensions.size(), 1U);
    const Dimension one = document.activeContent().dimensions[0];
    EXPECT_EQ(one.kind, Dimension::Kind::Diameter);
    EXPECT_EQ(textOf(one, {}, document.model().units), "\u00d8 80 mm");
    EXPECT_NEAR(one.b.x, 140, 1);
    EXPECT_NEAR(one.offset.x, 40, 2);
    const auto [p, q] = lineOf(one, {});
    EXPECT_TRUE(same(p, one.b));
    EXPECT_NEAR(q.x, 180, 1);
    // It goes with the circle, and is kept in the file.
    hand.editor.selectAll();
    Selection circle;
    for (const Entity& e : document.selection())
        if (e.kind != Entity::Kind::Dimension)
            circle.insert(e);
    document.begin("Move");
    transformEntities(document, circle, Transform::translation({0, 0, 30}));
    document.change().notation.place = Notation::Place::Within;
    document.change().notation.textFont = "Serif";
    document.change().notation.dimensionColor = Color{200, 0, 0, 255};
    document.commit();
    EXPECT_NEAR(document.activeContent().dimensions[0].b.z, 30, 1e-9);
    const file::Contents back = file::read(file::write({document.model(), hand.editor.camera(), {}}));
    EXPECT_EQ(back.model.root().dimensions[0].kind, Dimension::Kind::Diameter);
    EXPECT_EQ(back.model.notation, document.model().notation);

    hand.use(ToolKind::Arc);
    hand.click({300, 0, 0});
    hand.click({400, 0, 0});
    hand.move({350, 40, 0});
    ASSERT_TRUE(hand.type("50"));
    hand.use(ToolKind::Dimension);
    Curve arc;
    Vec3 middle;
    for (const Id e : hand.mesh().edges.ids())
        if (hand.mesh().edges[e].curve != NONE && hand.mesh().curves[hand.mesh().edges[e].curve].kind == Curve::Kind::Arc)
        {
            arc = hand.mesh().curves[hand.mesh().edges[e].curve];
            middle = lerp(hand.mesh().position(hand.mesh().edges[e].a), hand.mesh().position(hand.mesh().edges[e].b), 0.4);
        }
    hand.click(middle);
    hand.click(arc.center);
    ASSERT_EQ(document.activeContent().dimensions.size(), 2U);
    EXPECT_EQ(textOf(document.activeContent().dimensions[1], {}, document.model().units), "R 50 mm");
}

TEST(Hiding, WorksForTextsDimensionsGuidesAndSections)
{
    Hand hand;
    Document& document = hand.editor.document;
    document.begin("Marks");
    Definition& d = document.active();
    d.dimensions.add({{0, 0, 0}, {100, 0, 0}, {0, -50, 0}, "", 0});
    d.notes.add({"Here", {0, 50, 0}, {10, 0, 60}, false, {}, 0});
    d.guides.add({{0, 80, 0}, X_AXIS});
    Section section;
    section.plane = Plane::through({50, 0, 0}, X_AXIS);
    section.center = {50, 0, 0};
    d.sections.add(section);
    document.commit();
    hand.editor.selectAll();
    ASSERT_EQ(document.selection().size(), 4U);
    commands::setHidden(document, true);
    EXPECT_TRUE(document.selection().empty());
    hand.editor.selectAll();
    EXPECT_TRUE(document.selection().empty());
    const file::Contents back = file::read(file::write({document.model(), hand.editor.camera(), {}}));
    EXPECT_TRUE(back.model.root().dimensions[0].hidden && back.model.root().notes[0].hidden && back.model.root().guides[0].hidden && back.model.root().sections[0].hidden);
    commands::showAll(document);
    hand.editor.selectAll();
    EXPECT_EQ(document.selection().size(), 4U);
}

TEST(MarkTools, ALineIsSeenWhileOneWrites)
{
    Hand hand;
    hand.box(100, 100, 50);
    std::function<void(std::optional<std::string>)> end;
    hand.editor.writeText = [&](Vec2, const std::string&, bool lines, std::function<void(std::optional<std::string>)> done) {
        EXPECT_TRUE(lines);
        end = std::move(done);
    };
    const auto lines = [&] {
        Overlay overlay;
        hand.editor.tool().draw(overlay);
        return overlay.lines.size();
    };
    hand.use(ToolKind::Text);
    for (const bool keeps : {false, true})
    {
        hand.click({50, 50, 50});
        hand.click({160, 60, 50});
        ASSERT_TRUE(end);
        EXPECT_EQ(lines(), 1U);
        EXPECT_TRUE(hand.editor.document.activeContent().notes.empty());
        std::exchange(end, {})(keeps ? std::optional<std::string>("One\nTwo") : std::nullopt);
        EXPECT_EQ(lines(), 0U);
        EXPECT_EQ(hand.editor.document.activeContent().notes.size(), keeps ? 1U : 0U);
    }
    EXPECT_EQ(hand.editor.document.activeContent().notes[*hand.editor.document.activeContent().notes.ids().begin()].text, "One\nTwo");
    EXPECT_EQ(hand.editor.toolKind(), ToolKind::Text);
}

TEST(MarkTools, TheLineGoesToTheFirstLineOfAText)
{
    Hand hand;
    Note note;
    note.text = "One";
    for (const double way : {-1.0, 1.0})
    {
        note.offset = hand.editor.camera().right() * (way * 100);
        const LabelBox one = labelOf(note, {}, hand.editor.projection(), {}).value();
        Note more = note;
        more.text = "One\nTwo and more";
        const LabelBox two = labelOf(more, {}, hand.editor.projection(), {}).value();
        EXPECT_NEAR(one.at.y, two.at.y, 1e-9);
        EXPECT_GT(two.size.y, one.size.y);
        EXPECT_EQ(two.toRight, way < 0);
        EXPECT_NEAR(way < 0 ? one.at.x + one.size.x : one.at.x, way < 0 ? two.at.x + two.size.x : two.at.x, 1e-9);
    }
}

TEST(Commands, WhatIsSelectedHasAName)
{
    Hand hand;
    Document& document = hand.editor.document;
    const auto name = [&] { return commands::selectionName(document); };
    EXPECT_EQ(name(), "No Selection");
    hand.box(200, 100, 80);
    document.select({{Entity::Kind::Face, *hand.mesh().faces.ids().begin()}});
    EXPECT_EQ(name(), "Face");
    Selection edges;
    for (const Id e : hand.mesh().edges.ids())
        edges.insert({Entity::Kind::Edge, e});
    document.select(edges);
    EXPECT_EQ(name(), "12 Edges");
    hand.editor.selectAll();
    EXPECT_EQ(name(), "18 Entities");
    commands::makeInstance(document, Definition::Kind::Component, "Block", "", true);
    EXPECT_EQ(name(), "Solid Component (1 in the model)");
    document.begin("Copy");
    Instance copy = document.activeContent().instances[document.selection().begin()->id];
    copy.at = Transform::translation({500, 0, 0}) * copy.at;
    document.active().instances.add(copy);
    document.commit();
    hand.editor.selectAll();
    EXPECT_EQ(name(), "2 Solid Components (2 in the model)");
}

TEST(MarkTools, WritingAgainIsOneStep)
{
    Hand hand;
    Document& document = hand.editor.document;
    document.begin("Marks");
    document.active().dimensions.add({{0, 0, 0}, {100, 0, 0}, {0, -50, 0}, "", 0});
    document.commit();
    hand.editor.writeText = [](Vec2, const std::string& present, bool lines, const std::function<void(std::optional<std::string>)>& done) {
        EXPECT_EQ(present, "");
        EXPECT_FALSE(lines);
        done("Door");
    };
    hand.editor.writeAgain({Entity::Kind::Dimension, 0});
    EXPECT_EQ(document.activeContent().dimensions[0].text, "Door");
    hand.editor.undo();
    EXPECT_EQ(document.activeContent().dimensions[0].text, "");
}

TEST(File, KeepsWhatTheCommandsMake)
{
    Hand hand;
    hand.box(200, 100, 80);
    Document& document = hand.editor.document;
    commands::addLayer(document);
    hand.editor.selectAll();
    commands::makeInstance(document, Definition::Kind::Component, "Block", "A block", true);
    commands::change(document, "Scene", [&](Model& model) { model.scenes.push_back(commands::sceneOf(document, hand.editor.camera(), "One")); model.scenes[0].picture = std::make_shared<const Bytes>(Bytes{1, 2, 3}); });
    const file::Contents back = file::read(file::write({document.model(), hand.editor.camera(), {}}));
    EXPECT_EQ(back.model.definitions.size(), 2U);
    const Definition& block = back.model.definition(back.model.root().instances[0].definition);
    EXPECT_EQ(block.name, "Block");
    EXPECT_TRUE(block.facesCamera);
    EXPECT_EQ(block.mesh.faces.size(), 6U);
    ASSERT_EQ(back.model.scenes.size(), 1U);
    EXPECT_EQ(back.model.scenes[0].camera, hand.editor.camera());
    ASSERT_TRUE(back.model.scenes[0].picture);
    EXPECT_EQ(*back.model.scenes[0].picture, (Bytes{1, 2, 3}));
}

TEST(MarkTools, OnlyTheTextIsMovedByItself)
{
    Hand hand;
    hand.box(200, 100, 80);
    Editor& editor = hand.editor;
    Document& document = editor.document;
    document.begin("Marks");
    document.active().notes.add({"Corner", {200, 0, 80}, {40, -20, 60}, false, {}, 0});
    document.active().dimensions.add({{0, 0, 0}, {200, 0, 0}, {0, -50, 0}, "", 0});
    document.active().dimensions.add({{0, 0, 0}, {50, 0, 0}, {30, 0, 0}, "", 0, Dimension::Kind::Radius});
    document.commit();
    const auto note = [&]() -> const Note& { return document.activeContent().notes[0]; };
    const auto move = [&](Vec3 from, Vec2 by) {
        const Vec2 a = hand.at(from);
        editor.mouseMove(a, {});
        editor.mouseDown(a, {});
        editor.mouseMove(a + by * 0.5, {});
        editor.mouseMove(a + by, {});
        editor.mouseUp(a + by, {});
    };
    // With the Move tool: the arrow stays at the corner, and the text goes with the mouse.
    document.select({{Entity::Kind::Note, 0}});
    hand.use(ToolKind::Move);
    const Vec2 before = hand.at(note().anchor + note().offset);
    move(note().anchor + note().offset, {60, -30});
    EXPECT_EQ(note().anchor, (Vec3{200, 0, 80}));
    EXPECT_NEAR(length(hand.at(note().anchor + note().offset) - (before + Vec2{60, -30})), 0, 1e-6);
    // The line of a dimension stays at a right angle to what it measures.
    document.select({{Entity::Kind::Dimension, 0}});
    hand.use(ToolKind::Move);
    const Vec2 from = hand.at({100, -50, 0}), to = hand.at({130, -120, 0});
    move({100, -50, 0}, to - from);
    const Dimension& line = document.activeContent().dimensions[0];
    EXPECT_EQ(line.a, (Vec3{0, 0, 0}));
    EXPECT_NEAR(distance(line.offset, {0, -120, 0}), 0, 1e-6);
    // The one of a radius turns around the center.
    document.begin("Move");
    transformEntities(document, {{Entity::Kind::Dimension, 1}}, Transform::translation({-80, 100, 0}));
    document.commit();
    const Dimension& round = document.activeContent().dimensions[1];
    EXPECT_NEAR(distance(round.b, {0, 50, 0}), 0, 1e-9);
    EXPECT_NEAR(distance(round.offset, {0, 50, 0}), 0, 1e-9);
    // With what they are on they go as a whole.
    editor.selectAll();
    const Selection all = document.selection();
    document.begin("Move");
    transformEntities(document, all, Transform::translation({0, 0, 10}));
    document.commit();
    EXPECT_EQ(note().anchor, (Vec3{200, 0, 90}));
}

TEST(MarkTools, ATextBesideItsPlaceStaysThereWhenTheViewTurns)
{
    Hand hand;
    Editor& editor = hand.editor;
    Document& document = editor.document;
    hand.box(200, 100, 80);
    document.begin("Marks");
    document.active().notes.add({"Corner", {200, 0, 80}, {40, -20, 60}, false, {}, 0});
    document.commit();
    document.select({{Entity::Kind::Note, 0}});
    const auto note = [&]() -> const Note& { return document.activeContent().notes[0]; };
    const auto box = [&] { return labelOf(note(), {}, editor.projection(), document.model().notation).value(); };
    const Vec2 was = box().at;
    editor.setLeader(Note::Leader::View);
    EXPECT_NEAR(length(box().at - was), 0, 1e-6);
    const Vec2 beside = box().at - hand.at(note().anchor);
    editor.orbit({500, 400}, {700, 450});
    EXPECT_NEAR(length(box().at - hand.at(note().anchor) - beside), 0, 1e-6);
    // It is moved by pixels then.
    hand.use(ToolKind::Move);
    const Vec2 a = box().middle();
    editor.mouseMove(a, {});
    editor.mouseDown(a, {});
    editor.mouseMove(a + Vec2{10, 5}, {});
    editor.mouseMove(a + Vec2{25, 5}, {});
    editor.mouseUp(a + Vec2{25, 5}, {});
    EXPECT_NEAR(length(box().at - hand.at(note().anchor) - beside - Vec2{25, 5}), 0, 1e-6);
    EXPECT_FALSE(document.isRunning());
    const Vec2 now = box().at;
    editor.setLeader(Note::Leader::Fixed);
    EXPECT_NEAR(length(box().at - now), 0, 1e-6);
    document.begin("Look");
    document.active().notes[0].end = Notation::End::Dot;
    document.active().notes[0].leader = Note::Leader::None;
    document.commit();
    const file::Contents back = file::read(file::write({document.model(), editor.camera(), {}}));
    EXPECT_EQ(back.model.root().notes[0].end, Notation::End::Dot);
    EXPECT_EQ(back.model.root().notes[0].leader, Note::Leader::None);
}

TEST(MarkTools, ATextOnTheLeftIsBeforeItsLine)
{
    Hand hand;
    const Projection seen = hand.editor.projection();
    const Vec3 right = seen.camera().right();
    const Note onRight{"Text", {}, right * 100, false, {}, 0}, onLeft{"Text", {}, right * -100, false, {}, 0};
    const auto a = labelOf(onRight, {}, seen, {}), b = labelOf(onLeft, {}, seen, {});
    ASSERT_TRUE(a && b);
    EXPECT_GT(a->at.x, seen.toPixel(right * 100)->x);
    EXPECT_LT(b->at.x + b->size.x, seen.toPixel(right * -100)->x);
}

TEST(MarkTools, ATextCanLookDifferentFromTheOthers)
{
    Hand hand;
    Document& document = hand.editor.document;
    document.begin("Marks");
    document.active().notes.add({"One", {}, {0, 0, 100}, false, {}, 0});
    document.active().notes.add({"Two", {}, {0, 0, 200}, false, {}, 0});
    document.active().dimensions.add({{0, 0, 0}, {2000, 0, 0}, {0, -50, 0}, "", 0});
    document.commit();
    document.select({{Entity::Kind::Note, 0}, {Entity::Kind::Dimension, 0}});
    commands::changeWriting(document, [](OwnWriting& w) { w.size = 30; w.color = Color{200, 0, 0, 255}; });
    commands::setEnds(document, Notation::End::Slash);
    commands::setPlace(document, Notation::Place::Above);
    commands::change(document, "Size", [](Model& m) { m.notation.textSize = 9; m.notation.textFont = "Some"; });

    const file::Contents back = file::read(file::write({document.model(), hand.editor.camera(), {}}));
    for (const Model* model : {&document.model(), &back.model})
    {
        const Definition& d = model->root();
        const Notation& usual = model->notation;
        EXPECT_EQ(d.notes[0].writing(usual), (Writing{"Some", 30, Color{200, 0, 0, 255}}));
        EXPECT_EQ(d.notes[1].writing(usual), (Writing{"Some", 9, {}}));
        EXPECT_EQ(d.notes[0].end, Notation::End::Slash);
        EXPECT_FALSE(d.notes[1].end);
        EXPECT_EQ(d.dimensions[0].writing(usual).size, 30);
        EXPECT_EQ(d.dimensions[0].end, Notation::End::Slash);
        EXPECT_EQ(d.dimensions[0].place, Notation::Place::Above);
    }
    const auto size = [&](Id n) { return labelOf(document.activeContent().notes[n], {}, hand.editor.projection(), document.model().notation).value().size; };
    EXPECT_GT(size(0).y, size(1).y * 2);
}

TEST(MarkTools, DimensionsThatCannotBeReadAreHidden)
{
    Hand hand;
    Model model;
    const Dimension one{{0, 0, 0}, {1000, 0, 0}, {0, -50, 0}, "", 0};
    Camera camera;
    camera.target = {500, 0, 0};
    camera.eye = {500, -8000, 100};
    const Projection across(camera, 800, 600);
    camera.eye = {-8000, 0, 100};
    const Projection along(camera, 800, 600);
    EXPECT_TRUE(labelOf(one, {}, across, model) && labelOf(one, {}, along, model));
    model.notation.flattest = 15;
    EXPECT_TRUE(isLegible(one, {}, across, model.notation));
    EXPECT_FALSE(isLegible(one, {}, along, model.notation));
    EXPECT_FALSE(labelOf(one, {}, along, model));
    model.notation.flattest = 0;
    model.notation.shortest = 50;
    EXPECT_TRUE(isLegible(one, {}, across, model.notation));
    EXPECT_FALSE(isLegible(one, {}, along, model.notation));
    model.notation.shortest = 500;
    EXPECT_FALSE(isLegible(one, {}, across, model.notation));
}

TEST(MarkTools, TheTextOfADimensionCanStandBesideIt)
{
    Hand hand;
    const Projection seen = hand.editor.projection();
    Model model;
    Dimension one{{0, 0, 0}, {200, 0, 0}, {0, -50, 0}, "", 0};
    const Vec2 start = seen.toPixel({0, -50, 0}).value(), end = seen.toPixel({200, -50, 0}).value();
    one.where = Dimension::Where::End;
    const auto after = labelOf(one, {}, seen, model);
    one.where = Dimension::Where::Start;
    const auto before = labelOf(one, {}, seen, model);
    ASSERT_TRUE(before && after);
    EXPECT_FALSE(after->contains(end));
    EXPECT_FALSE(before->contains(start));
    EXPECT_GT(dot(after->middle() - end, end - start), 0);
    EXPECT_LT(dot(before->middle() - start, end - start), 0);
}

TEST(Commands, ARadiusStaysOneInAGroup)
{
    Hand hand;
    Document& document = hand.editor.document;
    hand.box(200, 100, 80);
    document.begin("Marks");
    document.active().dimensions.add({{0, 0, 0}, {50, 0, 0}, {30, 0, 0}, "", 0, Dimension::Kind::Radius, true});
    document.commit();
    hand.editor.selectAll();
    Selection all = document.selection();
    all.insert({Entity::Kind::Dimension, 0});
    document.select(all);
    commands::makeInstance(document, Definition::Kind::Group, "");
    const Id group = *document.activeContent().instances.ids().begin();
    const Definition& inside = document.model().definition(document.activeContent().instances[group].definition);
    ASSERT_EQ(inside.dimensions.size(), 1U);
    const Dimension& one = inside.dimensions[*inside.dimensions.ids().begin()];
    EXPECT_EQ(one.kind, Dimension::Kind::Radius);
    EXPECT_TRUE(one.hidden);
}
