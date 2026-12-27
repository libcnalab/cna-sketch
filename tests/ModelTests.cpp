// SPDX-License-Identifier: MIT
#include <gtest/gtest.h>

#include <unistd.h>

#include "core/Document.hpp"
#include "core/File.hpp"
#include "core/Zip.hpp"

using namespace sketch;

namespace
{
    void drawBox(Mesh& mesh, Vec3 at, double size)
    {
        const std::vector<Vec3> loop{at, at + Vec3{size, 0, 0}, at + Vec3{size, size, 0}, at + Vec3{0, size, 0}};
        const auto made = mesh.addPath(loop, true, {});
        mesh.pushPull(made.faces.at(0), mesh.faces[made.faces[0]].plane.normal.z * size);
    }
}

TEST(Document, UndoAndRedo)
{
    Document document;
    int told = 0;
    document.onChange = [&] { ++told; };
    document.begin("Box");
    drawBox(document.mesh(), {}, 100);
    document.commit();
    EXPECT_EQ(told, 1);
    EXPECT_TRUE(document.isModified());
    EXPECT_EQ(document.undoName(), "Box");
    document.markSaved();
    document.begin("More");
    drawBox(document.mesh(), {500, 0, 0}, 100);
    document.restart();
    EXPECT_EQ(document.model().root().mesh.faces.size(), 6U);
    drawBox(document.mesh(), {700, 0, 0}, 100);
    document.commit();
    EXPECT_EQ(document.model().root().mesh.faces.size(), 12U);
    EXPECT_TRUE(document.isModified());
    document.undo();
    EXPECT_FALSE(document.isModified()) << "back to what was saved";
    EXPECT_EQ(document.model().root().mesh.faces.size(), 6U);
    document.undo();
    EXPECT_TRUE(document.model().root().empty());
    document.redo();
    document.redo();
    EXPECT_FALSE(document.canRedo());
    EXPECT_EQ(document.model().root().mesh.faces.size(), 12U);
    document.begin("Nothing");
    document.mesh().erase(document.mesh().edges.ids().list(), {});
    document.abort();
    EXPECT_EQ(document.model().root().mesh.faces.size(), 12U);
    EXPECT_THROW((void)document.change(), std::logic_error);
}

TEST(Document, OpenGroups)
{
    Document document;
    document.begin("Group");
    auto inner = std::make_shared<Definition>();
    inner->kind = Definition::Kind::Group;
    drawBox(inner->mesh, {}, 10);
    const Id d = document.change().definitions.add(inner);
    Instance instance;
    instance.definition = d;
    instance.at = Transform::translation({100, 0, 0});
    const Id i = document.active().instances.add(instance);
    document.commit();
    EXPECT_EQ(document.model().bounds().high, (Vec3{110, 10, 10}));
    document.open(i);
    EXPECT_EQ(document.activeDefinition(), d);
    EXPECT_EQ(document.activeTransform().point({}), (Vec3{100, 0, 0}));
    document.undo();
    EXPECT_TRUE(document.path().empty()) << "the open group is gone";
}

TEST(Units, ReadsLengths)
{
    Units mm;
    EXPECT_EQ(parseLength("300", mm), 300);
    EXPECT_EQ(parseLength(" 2.5m ", mm), 2500);
    EXPECT_EQ(parseLength("-10 cm", mm), -100);
    EXPECT_NEAR(*parseLength("5'", mm), 1524, 1e-9);
    EXPECT_NEAR(*parseLength("5' 3 1/2\"", mm), 1612.9, 1e-9);
    EXPECT_NEAR(*parseLength("5'3\"", mm), 1600.2, 1e-9);
    EXPECT_NEAR(*parseLength("1/2\"", mm), 12.7, 1e-9);
    EXPECT_FALSE(parseLength("", mm));
    EXPECT_FALSE(parseLength("x", mm));
    EXPECT_FALSE(parseLength("3 4", mm));
    EXPECT_FALSE(parseLength("--3", mm));
    EXPECT_FALSE(parseLength("nan", mm));
    EXPECT_EQ(parseLength("3", {Units::Length::Meters, 2, 1}), 3000);
    EXPECT_EQ(splitList("300, 200"), (std::vector<std::string>{"300", "200"}));
    EXPECT_EQ(splitList("300;200;100").size(), 3U);
}

TEST(Units, WritesLengths)
{
    EXPECT_EQ(formatLength(1200, {}), "1200 mm");
    EXPECT_EQ(formatLength(1200.4, {}), "~ 1200 mm");
    EXPECT_EQ(formatLength(1234, {Units::Length::Meters, 2, 1}), "~ 1.23 m");
    EXPECT_EQ(formatLength(1612.9, {Units::Length::FeetAndInches, 4, 1}), "5' 3 1/2\"");
    EXPECT_EQ(formatLength(1524, {Units::Length::FeetAndInches, 4, 1}), "5'");
    EXPECT_EQ(formatLength(0, {Units::Length::FeetAndInches, 4, 1}), "0\"");
    EXPECT_EQ(formatArea(2e6, {Units::Length::Meters, 2, 1}), "2.00 m²");
    EXPECT_EQ(formatArea(2e6, {}), "2.00 m²");
    EXPECT_EQ(formatArea(200, {}), "200.00 mm²");
    EXPECT_EQ(formatVolume(1.968e11, {}), "196.80 m³");
    EXPECT_EQ(formatAngle(0.5235987755982988, {}), "30.0°");
    EXPECT_EQ(formatAngle(1, {}), "~ 57.3°");
}

TEST(File, KeepsEverything)
{
    file::Contents contents;
    Model& model = contents.model;
    const Id unused = model.materials.add({"Gone", {}, "", 1000, 1000});
    const Id brick = model.materials.add({"Brick", {180, 90, 60, 255}, "brick.png", 400, 200});
    model.materials.remove(unused); // the numbers in the file have no gaps
    model.textures["brick.png"] = std::make_shared<const Bytes>(Bytes{1, 2, 3, 4});
    const Id walls = model.layers.add({"Walls", false, {1, 2, 3, 255}});
    auto root = std::make_shared<Definition>();
    drawBox(root->mesh, {1.0 / 3, 0.1, 0}, 100);
    const Id face = *root->mesh.faces.ids().begin();
    root->mesh.faces[face].look.front = brick;
    root->mesh.faces[face].look.layer = walls;
    root->mesh.edges[0].soft = true;
    root->mesh.edges[0].curve = root->mesh.curves.add({Curve::Kind::Arc, {1, 2, 3}, X_AXIS, 7, 12});
    root->guides.add({{1, 2, 3}, X_AXIS});
    root->guides.add({{4, 5, 6}, {}, {}, Vec3{7, 8, 9}});
    root->notes.add({"Hello \xc5\xbeluť", {1, 0, 0}, {0, 0, 5}, false, {}, 0});
    root->dimensions.add({{0, 0, 0}, {100, 0, 0}, {0, -20, 0}, "", 0});
    const Id cut = root->sections.add({"Cut", Plane::through({50, 0, 0}, X_AXIS), {50, 0, 0}, 300, true, 0});
    auto chair = std::make_shared<Definition>();
    chair->kind = Definition::Kind::Component;
    chair->name = "Chair";
    drawBox(chair->mesh, {}, 10);
    Instance instance;
    instance.definition = 1;
    instance.at = Transform::rotation({}, Z_AXIS, 0.3);
    instance.material = brick;
    instance.locked = true;
    root->instances.add(instance);
    model.definitions[Model::ROOT] = root;
    model.definitions.add(chair);
    model.units = {Units::Length::Centimeters, 1, 2};
    model.style.xray = true;
    model.style.sky = {9, 8, 7, 255};
    model.shadows.shown = true;
    Scene scene;
    scene.name = "Front";
    scene.camera.perspective = false;
    scene.hiddenLayers = {walls};
    scene.activeSection = cut;
    scene.keepsShadows = false;
    model.scenes.push_back(scene);
    contents.camera.eye = {1, 2, 3};
    contents.thumbnail = {5, 6};

    const Bytes data = file::write(contents);
    const auto again = file::read(data);
    EXPECT_EQ(file::write(again), data) << "nothing changes on the way";
    EXPECT_EQ(again.camera, contents.camera);
    EXPECT_EQ(again.thumbnail, contents.thumbnail);
    const Mesh& mesh = again.model.root().mesh;
    EXPECT_EQ(mesh.faces.size(), 6U);
    EXPECT_NE(mesh.findVertex({1.0 / 3, 0.1, 0}, 0), NONE) << "to the last bit";
    EXPECT_EQ(again.model.materials.size(), 1U);
    EXPECT_EQ(again.model.materials[0].name, "Brick");
    EXPECT_EQ(mesh.faces[0].look.front, 0U);
    EXPECT_FALSE(again.model.layers[1].visible);
    EXPECT_EQ(again.model.definition(1).name, "Chair");
    EXPECT_EQ(again.model.root().instances[0].at, instance.at);
    EXPECT_EQ(again.model.style, model.style);
    EXPECT_EQ(again.model.root().guides[1].from, (std::optional<Vec3>{Vec3{7, 8, 9}}));
    EXPECT_FALSE(again.model.root().guides[0].from);
    EXPECT_EQ(again.model.units, model.units);
    EXPECT_FALSE(again.model.scenes[0].keepsShadows);
    EXPECT_EQ(again.model.scenes[0].activeSection, 0U);
}

TEST(File, RefusesWhatIsNotAModel)
{
    EXPECT_THROW((void)file::read({}), std::runtime_error);
    EXPECT_THROW((void)file::read(Bytes(100, 7)), std::runtime_error);
    file::Contents contents;
    auto root = std::make_shared<Definition>();
    drawBox(root->mesh, {}, 100);
    contents.model.definitions[0] = root;
    const Bytes good = file::write(contents);
    // Any byte changed and any length: an exception with a sentence, or the same model, never a crash.
    for (std::size_t i = 0; i < good.size(); i += 3)
    {
        Bytes bad = good;
        bad[i] ^= 0x5a;
        try
        {
            (void)file::read(bad);
        }
        catch (const std::runtime_error& error)
        {
            EXPECT_NE(std::string(error.what()), "");
        }
        bad = good;
        bad.resize(i);
        EXPECT_THROW((void)file::read(bad), std::runtime_error);
    }
    const auto with = [&](const std::string& manifest, const std::string& model) {
        return zip::pack({{"manifest.json", Bytes(manifest.begin(), manifest.end())}, {"model.json", Bytes(model.begin(), model.end())}});
    };
    const std::string ours = R"({"format":"csk","version":1})";
    // The ground of old was only painted behind the model.
    const Style old = file::read(with(ours, R"({"style":{"ground":true,"colors":{"background":"#ffffffff","ground":"#37373733"}},"definitions":[{}]})")).model.style;
    EXPECT_FALSE(old.showGround);
    EXPECT_EQ(old.background, (Color{215, 215, 215, 255}));
    file::Contents grounded;
    grounded.model.style.showGround = true;
    EXPECT_EQ(file::read(file::write(grounded)).model.style, grounded.model.style);
    grounded.model.style.groundFromBelow = false;
    EXPECT_EQ(file::read(file::write(grounded)).model.style, grounded.model.style);
    // One face that is not flat and one edge without a length do not cost the whole drawing.
    const file::Contents saved = file::read(with(ours, R"({"definitions":[{"mesh":{"vertices":[[0,0,0],[100,0,0],[100,100,0],[0,100,50],[300,0,0],[400,0,0],[400,100,0],[500,0,0],[500,0,0]],
        "edges":[[0,1],[1,2],[2,3],[3,0],[4,5],[5,6],[6,4],[7,8]],"faces":[{"loops":[[0,1,2,3]]},{"loops":[[4,5,6]]}]}}]})"));
    EXPECT_EQ(saved.damaged, 2);
    EXPECT_EQ(saved.model.root().mesh.faces.size(), 1U);
    EXPECT_EQ(saved.model.root().mesh.edges.size(), 7U);
    EXPECT_TRUE(saved.model.root().mesh.problems().empty());
    EXPECT_THROW((void)file::read(with(R"({"format":"csk","version":2})", "{}")), std::runtime_error);
    EXPECT_THROW((void)file::read(with(ours, "{")), std::runtime_error);
    EXPECT_THROW((void)file::read(with(ours, R"({"definitions":[{"instances":[{"definition":0,"at":[1,0,0,0,1,0,0,0,1,0,0,0]}]}]})")), std::runtime_error);
    EXPECT_THROW((void)file::read(with(ours, R"({"definitions":[{"mesh":{"vertices":[[0,0,0]],"edges":[[0,5]],"faces":[]}}]})")), std::runtime_error);
    EXPECT_NO_THROW((void)file::read(with(ours, R"({"definitions":[{}],"somethingNew":1})")));
}

TEST(File, SavesWholeOrNotAtAll)
{
    const auto directory = std::filesystem::temp_directory_path() / ("sketch-test-" + std::to_string(::getpid()));
    std::filesystem::create_directory(directory);
    const auto path = directory / "a.csk";
    file::save(path, {});
    EXPECT_TRUE(file::load(path).model.root().empty());
    EXPECT_FALSE(std::filesystem::exists(directory / "a.csk.saving"));
    EXPECT_THROW(file::save(directory / "missing" / "a.csk", {}), std::runtime_error);
    std::filesystem::remove_all(directory);
}
