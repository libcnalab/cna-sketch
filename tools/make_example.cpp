// SPDX-License-Identifier: MIT
// Writes examples/house.csk, a model that has something of everything. usage: make_example house.csk
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

#include "core/Commands.hpp"
#include "core/File.hpp"
#include "core/Library.hpp"

using namespace sketch;

namespace
{
    /// The face that looks a way and lies farthest that way.
    Id faceTowards(const Mesh& mesh, Vec3 way)
    {
        Id best = NONE;
        double far = -1e300;
        for (const Id f : mesh.faces.ids())
            if (const Plane& plane = mesh.faces[f].plane; std::abs(dot(plane.normal, way)) > 0.999)
                if (const double d = dot(mesh.vertices[mesh.faces[f].outer.front()].position, way); d > far)
                    far = d, best = f;
        return best;
    }
    void box(Mesh& mesh, Vec3 low, Vec3 high)
    {
        mesh.addPath({low, {high.x, low.y, low.z}, {high.x, high.y, low.z}, {low.x, high.y, low.z}}, true);
        Id bottom = NONE;
        for (const Id f : mesh.faces.ids())
            if (std::abs(mesh.faces[f].plane.normal.z) > 0.999 && std::abs(mesh.vertices[mesh.faces[f].outer.front()].position.z - low.z) < 1e-6)
                bottom = f;
        mesh.pushPull(bottom, mesh.faces[bottom].plane.normal.z > 0 ? high.z - low.z : low.z - high.z);
        mesh.orientLike(faceTowards(mesh, Z_AXIS));
        if (mesh.faces[faceTowards(mesh, Z_AXIS)].plane.normal.z < 0)
        {
            const auto all = mesh.faces.ids().list();
            for (const Id f : all)
                mesh.reverse(f);
        }
    }
    Id materialOf(Document& document, const char* name)
    {
        if (const Id known = document.model().findMaterial(name); known != NONE)
            return known;
        const auto& all = library::materials();
        const auto at = std::ranges::find_if(all, [&](const auto& entry) { return entry.material.name == name; });
        return commands::addMaterial(document, at->material, library::pictureOf(at->material));
    }
    Id define(Document& document, Definition definition)
    {
        document.begin("Add");
        const Id id = document.change().definitions.add(std::make_shared<const Definition>(std::move(definition)));
        document.commit();
        return id;
    }
    /// A group goes as soon as nothing uses it, so it comes together with its instance.
    void putGroup(Document& document, Definition definition, const char* name, Id layer = 0)
    {
        document.begin("Add");
        const Id id = document.change().definitions.add(std::make_shared<const Definition>(std::move(definition)));
        document.active().instances.add({id, {}, name, NONE, layer, false, false});
        document.commit();
    }
    void put(Document& document, Id definition, const Transform& at, Id layer = 0)
    {
        document.begin("Add");
        document.active().instances.add({definition, at, {}, NONE, layer, false, false});
        document.commit();
    }
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return std::fprintf(stderr, "usage: %s house.csk\n", argv[0]), 2;
    Document document;
    commands::change(document, "Title", [](Model& m) {
        m.title = "House";
        m.description = "An example made by tools/make_example.cpp";
        m.units.decimals = 0;
    });
    const Id brick = materialOf(document, "Red Brick"), roof = materialOf(document, "Clay Roof"), grass = materialOf(document, "Grass"), glass = materialOf(document, "Blue Glass"), wood = materialOf(document, "Dark Boards"),
             pine = materialOf(document, "Pine Boards"), green = materialOf(document, "Green"), white = materialOf(document, "White"), paving = materialOf(document, "Paving");
    const Id garden = commands::addLayer(document), measures = commands::addLayer(document);
    commands::changeLayer(document, garden, {"Garden", true, {90, 160, 70, 255}});
    commands::changeLayer(document, measures, {"Dimensions", true, {60, 90, 200, 255}});

    // The house: walls, and the ridge drawn over them and lifted.
    Definition house;
    house.kind = Definition::Kind::Group;
    box(house.mesh, {0, 0, 0}, {8000, 6000, 3000});
    const auto ridge = house.mesh.addPath({Vec3{0, 3000, 3000}, Vec3{8000, 3000, 3000}});
    std::map<Id, Vec3> lift;
    for (const Id e : ridge.edges)
        for (const Id v : {house.mesh.edges[e].a, house.mesh.edges[e].b})
            lift[v] = house.mesh.vertices[v].position + Vec3{0, 0, 2200};
    house.mesh.moveVertices(lift);
    for (const Id f : house.mesh.faces.ids())
    {
        const Vec3 n = house.mesh.faces[f].plane.normal;
        house.mesh.faces[f].look.front = std::abs(n.z) > 0.1 && std::abs(n.z) < 0.99 ? roof : brick;
    }
    putGroup(document, std::move(house), "House");

    Definition window;
    window.kind = Definition::Kind::Component;
    window.name = "Window";
    window.description = "1200 x 1300 mm";
    box(window.mesh, {0, -60, 0}, {1200, -1, 1300}); // a little before the wall
    const Id front = faceTowards(window.mesh, -Y_AXIS);
    for (const Id f : window.mesh.faces.ids())
        window.mesh.faces[f].look.front = white;
    for (const double x : {80.0, 640.0})
    {
        const auto pane = window.mesh.addPath({Vec3{x, -60, 80}, Vec3{x + 480, -60, 80}, Vec3{x + 480, -60, 1220}, Vec3{x, -60, 1220}}, true);
        for (const Id f : pane.faces)
            if (f != front && window.mesh.area(f) < 600000)
                window.mesh.faces[f].look.front = glass, (void)window.mesh.pushPull(f, -40);
    }
    const Id windowId = define(document, std::move(window));
    for (const double x : {900.0, 5900.0})
        put(document, windowId, Transform::translation({x, 0, 1000}));
    for (const double x : {1500.0, 3500.0, 5500.0})
        put(document, windowId, Transform::translation({8000, x - 600, 1000}) * Transform::rotation({}, Z_AXIS, std::numbers::pi / 2));

    Definition door;
    door.kind = Definition::Kind::Component;
    door.name = "Door";
    box(door.mesh, {0, -80, 0}, {1000, -1, 2100});
    for (const Id f : door.mesh.faces.ids())
        door.mesh.faces[f].look.front = wood;
    put(document, define(document, std::move(door)), Transform::translation({3500, 0, 0}));

    Definition tree;
    tree.kind = Definition::Kind::Component;
    tree.name = "Tree";
    box(tree.mesh, {-120, -120, 0}, {120, 120, 1200});
    for (const Id f : tree.mesh.faces.ids())
        tree.mesh.faces[f].look.front = pine;
    std::vector<Vec3> ring;
    for (int i = 0; i < 12; ++i)
        ring.push_back({900 * std::cos(i * std::numbers::pi / 6), 900 * std::sin(i * std::numbers::pi / 6), 1200});
    Mesh crown;
    for (int i = 0; i < 12; ++i)
        crown.addPath({ring[static_cast<std::size_t>(i)], ring[static_cast<std::size_t>((i + 1) % 12)], Vec3{0, 0, 4200}}, true);
    crown.addPath(ring, true, {});
    crown.orientLike(faceTowards(crown, -Z_AXIS));
    if (crown.faces[faceTowards(crown, -Z_AXIS)].plane.normal.z > 0)
        for (const Id f : crown.faces.ids().list())
            crown.reverse(f);
    for (const Id f : crown.faces.ids())
        crown.faces[f].look.front = green;
    for (const Id e : crown.edges.ids())
        if (std::abs(crown.vertices[crown.edges[e].a].position.z - crown.vertices[crown.edges[e].b].position.z) > 1)
            crown.edges[e].soft = crown.edges[e].smooth = true;
    (void)tree.mesh.insert(crown, {}, false);
    const Id treeId = define(document, std::move(tree));
    for (const Vec3 at : {Vec3{-2500, -1500, 0}, Vec3{10500, -2500, 0}, Vec3{11500, 4000, 0}, Vec3{-3000, 5500, 0}})
        put(document, treeId, Transform::translation(at) * Transform::rotation({}, Z_AXIS, at.x), garden);

    Definition ground;
    ground.kind = Definition::Kind::Group;
    ground.mesh.addPath({Vec3{-6000, -7000, -10}, Vec3{14000, -7000, -10}, Vec3{14000, 9000, -10}, Vec3{-6000, 9000, -10}}, true);
    ground.mesh.addPath({Vec3{3300, -7000, -10}, Vec3{3300, 0, -10}, Vec3{4700, 0, -10}, Vec3{4700, -7000, -10}});
    for (const Id f : ground.mesh.faces.ids().list())
    {
        if (ground.mesh.faces[f].plane.normal.z < 0)
            ground.mesh.reverse(f);
        ground.mesh.faces[f].look.front = ground.mesh.area(f) < 2e7 ? paving : grass;
    }
    putGroup(document, std::move(ground), "Ground", garden);

    document.begin("Notes");
    document.active().dimensions.add({{0, 0, 0}, {8000, 0, 0}, {0, -1500, 0}, {}, measures});
    document.active().dimensions.add({{8000, 0, 0}, {8000, 0, 3000}, {900, -900, 0}, {}, measures});
    document.active().notes.add({"Ridge", {8000, 3000, 5200}, {1200, -600, 900}, false, {}, measures});
    document.active().notes.add({"Example house", {}, {}, true, {0.02, 0.05}, measures});
    document.active().sections.add({"Section", {Y_AXIS * -1, -2500}, {4000, 2500, 2600}, 9500, false, 0});
    document.commit();

    Camera camera;
    camera.eye = {-9000, -15000, 8500};
    camera.target = {4000, 2000, 1500};
    commands::change(document, "Scenes", [&](Model& m) { m.scenes.push_back(commands::sceneOf(document, camera, "Garden")); });
    Camera cut = camera;
    cut.eye = {4000, -16000, 5000};
    commands::activateSection(document, *document.activeContent().sections.ids().begin());
    commands::change(document, "Scenes", [&](Model& m) {
        m.shadows.shown = false;
        m.scenes.push_back(commands::sceneOf(document, cut, "Section"));
    });
    commands::activateSection(document, NONE);
    commands::change(document, "Shadows", [](Model& m) {
        m.shadows.shown = true;
        m.shadows.month = 6;
        m.scenes[0].shadows = m.shadows;
    });
    Camera top = camera;
    top.eye = {4000, 1000, 30000};
    top.target = {4000, 1000, 0};
    top.up = Y_AXIS;
    top.perspective = false;
    top.height = 18000;
    commands::change(document, "Scenes", [&](Model& m) { m.scenes.push_back(commands::sceneOf(document, top, "Plan")); });

    int wrong = 0;
    for (const Id d : document.model().definitions.ids())
        for (const auto& problem : document.model().definition(d).mesh.problems())
            wrong += std::fprintf(stderr, "%s: %s\n", document.model().definition(d).name.c_str(), problem.c_str()) > 0 ? 1 : 0;
    file::save(argv[1], {document.model(), camera, {}});
    return wrong == 0 ? 0 : 1;
}
